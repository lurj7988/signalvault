"""
SignalVault - MQTT + SQLite
ESP32 学习信号后上报数据，后端用 SQLite 存储，发送时将信号数据下发给 ESP32。
"""

import sys
import json
import ssl
import sqlite3
import threading
from urllib.parse import urlparse
import paho.mqtt.client as mqtt

MQTT_URL = "mqtts://lurj7988.cn"
MQTT_CONTROL_TOPIC = "gate/control"
MQTT_STATUS_TOPIC = "gate/status"

DB_PATH = "gate_signals.db"

# 全局状态
mqtt_client = None
mqtt_connected = threading.Event()
status_event = threading.Event()
last_status = {}
# learn_result 在 MQTT 回调线程和主线程之间传递学习结果，
# 线程安全依赖 CPython GIL：一个线程写，另一个线程只在 wait 返回后读
learn_event = threading.Event()
learn_result = {}
pending_learn_name = None
pending_learn_lock = threading.Lock()


# ==================== SQLite ====================

def db_init():
    conn = sqlite3.connect(DB_PATH)
    try:
        conn.execute("""
            CREATE TABLE IF NOT EXISTS signals (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT UNIQUE NOT NULL,
                protocol TEXT NOT NULL,
                code TEXT,
                durations TEXT,
                created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
            )
        """)
        conn.commit()
    finally:
        conn.close()


def db_list_signals():
    conn = sqlite3.connect(DB_PATH)
    try:
        return conn.execute("SELECT name, protocol, code, created_at FROM signals ORDER BY id").fetchall()
    finally:
        conn.close()


def db_add_signal(name, protocol, code=None, durations=None):
    conn = sqlite3.connect(DB_PATH)
    try:
        conn.execute("INSERT OR REPLACE INTO signals (name, protocol, code, durations) VALUES (?, ?, ?, ?)",
                     (name, protocol, code, durations))
        conn.commit()
        return True
    except sqlite3.IntegrityError:
        print(f"[DB] Signal '{name}' already exists")
        return False
    finally:
        conn.close()


def db_delete_signal(name):
    conn = sqlite3.connect(DB_PATH)
    try:
        cursor = conn.execute("DELETE FROM signals WHERE name = ?", (name,))
        conn.commit()
        return cursor.rowcount > 0
    finally:
        conn.close()


def db_get_signal(name):
    conn = sqlite3.connect(DB_PATH)
    try:
        row = conn.execute("SELECT protocol, code, durations FROM signals WHERE name = ?", (name,)).fetchone()
        if not row:
            return None
        return {"protocol": row[0], "code": row[1], "durations": row[2]}
    finally:
        conn.close()


# ==================== MQTT ====================

def on_connect(client, userdata, flags, reason_code, properties=None):
    print(f"[MQTT] Connected (rc={reason_code})")
    client.subscribe(MQTT_STATUS_TOPIC)
    mqtt_connected.set()


def on_message(client, userdata, msg):
    global last_status, learn_result, pending_learn_name
    try:
        data = json.loads(msg.payload.decode())
        last_status = data
        status_event.set()
        print(f"[MQTT] Status: {json.dumps(data, ensure_ascii=False)}")

        # 学习成功：保存信号到数据库
        if data.get("action") == "learn" and data.get("status") == "ok":
            with pending_learn_lock:
                if pending_learn_name:
                    name = pending_learn_name
                    pending_learn_name = None
                    protocol = data.get("protocol")
                    code = data.get("code")
                    durations = json.dumps(data.get("durations")) if data.get("durations") else None
                    if db_add_signal(name, protocol, code, durations):
                        print(f"[DB] Saved signal '{name}' ({protocol})")
                    learn_result = data
                    learn_event.set()
        # 学习失败：清理 pending_learn_name，防止残留
        elif data.get("action") == "learn" and data.get("status") != "ok":
            with pending_learn_lock:
                if pending_learn_name:
                    print(f"[MQTT] Learn failed, clearing pending name '{pending_learn_name}'")
                    pending_learn_name = None
            learn_result = data
            learn_event.set()
    except json.JSONDecodeError:
        print(f"[MQTT] Raw: {msg.payload.decode()}")


def mqtt_init():
    global mqtt_client
    parsed_url = urlparse(MQTT_URL)
    mqtt_broker = parsed_url.hostname or parsed_url.path
    mqtt_port = parsed_url.port or (8883 if parsed_url.scheme == "mqtts" else 1883)

    mqtt_client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    mqtt_client.on_connect = on_connect
    mqtt_client.on_message = on_message
    if parsed_url.scheme == "mqtts":
        tls_context = ssl.create_default_context()
        mqtt_client.tls_set_context(tls_context)
    mqtt_client.connect(mqtt_broker, mqtt_port, 60)
    mqtt_client.loop_start()
    if not mqtt_connected.wait(timeout=10):
        print("[MQTT] 连接超时")


def send_command(payload: dict, timeout=5) -> dict:
    global last_status
    status_event.clear()
    last_status = {}
    mqtt_client.publish(MQTT_CONTROL_TOPIC, json.dumps(payload))
    print(f"[MQTT] Sent: {json.dumps(payload, ensure_ascii=False)}")
    if status_event.wait(timeout):
        return last_status
    return {"status": "error", "message": "Timeout waiting for ESP32"}


def do_learn(name: str, timeout=20) -> dict:
    global pending_learn_name
    learn_event.clear()
    learn_result.clear()
    with pending_learn_lock:
        pending_learn_name = name
    resp = send_command({"action": "learn", "timeout": timeout * 1000}, timeout=timeout)
    if learn_event.wait(timeout):
        return learn_result
    with pending_learn_lock:
        pending_learn_name = None
    return resp


def do_send(name: str) -> dict:
    signal = db_get_signal(name)
    if not signal:
        return {"status": "error", "message": f"Signal '{name}' not found"}
    payload = {"action": "send", "protocol": signal["protocol"]}
    if signal["protocol"] == "PT2262":
        payload["code"] = signal["code"]
    elif signal["durations"]:
        payload["durations"] = json.loads(signal["durations"])
    return send_command(payload)


# ==================== 命令行 ====================

def cmd_learn(name):
    print(f"学习信号 '{name}'，请在 15 秒内按遥控器...")
    resp = do_learn(name)
    if resp.get("status") == "ok":
        print(f"学习成功: {resp.get('protocol')} {resp.get('code', '')}")
    else:
        print(f"学习失败: {resp.get('message', 'unknown error')}")


def cmd_send(name):
    resp = do_send(name)
    print(f"发送{'成功' if resp.get('status') == 'ok' else '失败'}: {json.dumps(resp, ensure_ascii=False)}")


def cmd_delete(name):
    if db_delete_signal(name):
        print(f"已删除信号: {name}")
    else:
        print(f"信号 '{name}' 不存在")


def cmd_list():
    signals = db_list_signals()
    if signals:
        for name, protocol, code, created in signals:
            print(f"  {name} ({protocol}) [{created}]")
    else:
        print("(无信号)")


def print_usage():
    print("用法:")
    print("  signal_manager.py learn <name>   学习信号")
    print("  signal_manager.py send <name>    发送信号")
    print("  signal_manager.py delete <name>  删除信号")
    print("  signal_manager.py list           列出所有信号")
    print("  signal_manager.py                交互模式")


def interactive_mode():
    print("433MHz RF 信号管理")
    print("命令: learn <name> | send <name> | delete <name> | list | q 退出")
    print("-" * 50)

    while True:
        try:
            user_input = input("\n> ").strip()
        except (EOFError, KeyboardInterrupt):
            print()
            break

        if not user_input or user_input.lower() == "q":
            break

        parts = user_input.split(None, 1)
        cmd = parts[0].lower()
        arg = parts[1].strip() if len(parts) > 1 else ""

        if cmd == "learn" and arg:
            cmd_learn(arg)
        elif cmd == "send" and arg:
            cmd_send(arg)
        elif cmd == "delete" and arg:
            cmd_delete(arg)
        elif cmd == "delete":
            print("用法: delete <信号名>")
        elif cmd == "list":
            cmd_list()
        else:
            print("未知命令，可用: learn <name> | send <name> | delete <name> | list")

    print("再见!")


if __name__ == "__main__":
    db_init()
    mqtt_init()

    if len(sys.argv) > 1:
        cmd = sys.argv[1].lower()
        arg = sys.argv[2] if len(sys.argv) > 2 else ""

        if cmd == "learn" and arg:
            cmd_learn(arg)
        elif cmd == "send" and arg:
            cmd_send(arg)
        elif cmd == "delete" and arg:
            cmd_delete(arg)
        elif cmd == "list":
            cmd_list()
        else:
            print_usage()
    else:
        interactive_mode()

    mqtt_client.loop_stop()
