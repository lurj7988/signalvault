# PRD Quality Review — SignalVault PRD

## Overall verdict

The PRD is a solid, honest product specification that faithfully extends the brief. Brownfield mapping is explicit and accurate, user journeys drive real decisions, and the scope boundaries are clearly drawn. The main weaknesses are thin acceptance criteria on most functional requirements (risks downstream story creation), a missing glossary, and the absence of `[ASSUMPTION]` / `[NOTE FOR PM]` callouts at real tensions like the OQ-6 feedback black hole. Decision-ready for architecture handoff, but story creation will need to backfill testable conditions.

## Decision-readiness — adequate

The PRD surfaces honest trade-offs: the 433 fixed-code replay risk is acknowledged as unsolvable within scope (§11 risk 1), broker auth is flagged as a v1 must-do with a concrete consequence ("任意人可发码开门", §11 risk 2), and the feedback boundary at "RF emitted" is stated explicitly in three places (§6 NFR-4, §8, §11). The six Open Questions (§12) are genuinely open — OQ-1 through OQ-4 defer to architecture, OQ-5 is a PM decision, and OQ-6 raises a tension (feedback black hole vs. brief's "no history" boundary) that the brief didn't surface.

However, the PRD uses no `[NOTE FOR PM]` callouts despite OQ-6 being a canonical case for one — the tension between "发射回执止于已发送" and the user's desire to confirm door state is a real product decision, not an architecture question. Similarly, the decision to keep the broker public despite the auth gap is stated as a fait accompli (§7 "外网能力保留") without noting the trade-off (public broker = larger attack surface even with auth).

### Findings

- **high** Missing `[NOTE FOR PM]` at OQ-6 feedback black hole (§12 OQ-6, §8) — The tension between "发射成功回执" and "用户想确认门关了" is a product decision (should we store emission records? brief says no history), not an architecture question. Deferring this as "PM 待定" without a NOTE FOR PM callout in the body text means a reader could miss that this is unresolved. *Fix:* Add `[NOTE FOR PM — 反馈黑洞:是否补发射记录落库? brief 明确排除操作历史,但 OQ-6 场景的质量需求可能需要重新权衡]` at §8.
- **medium** Broker public-exposure trade-off not named (§7, §11 risk 2) — The PRD says broker stays public and auth will be added, but doesn't name the residual risk: a public broker with username/password auth is still internet-facing and any credential leak is a door-open event. The decision is reasonable for v1, but the trade-off should be explicit. *Fix:* Add a sentence noting that public broker + auth is a pragmatic v1 choice, not a security posture, and that credential rotation/revocation is not in v1 scope.

## Substance over theater — strong

The PRD earns its content. Personas (author and mother) are used in four named user journeys (§3.2) and directly drive the permission model (§3.3 administrator vs. ordinary member). The Vision (§13) is domain-specific (433MHz devices, ESP32 relay, family sharing) and cannot be swapped into another product. NFRs carry product-specific thresholds: NFR-3 (QoS1, ESP32 stateless), NFR-4 (feedback boundary at RF emission, no door sensors), NFR-6 (single family, 4 buttons, "数名成员"). There is no innovation theater — the PRD is honest that 433 fixed-code replay is a known limitation (§11) and that the product is "brownfield + new frontend" rather than a novel invention.

The only furniture-like element is the Vision section's forward-looking paragraph ("更远可探索滚动码设备支持...Home Assistant 联动"), which is the standard "future roadmap" placeholder. It's harmless at this scope but doesn't earn its space beyond convention.

### Findings

- **low** Vision forward-looking paragraph (§13 sentences 3-4) — "更远可探索滚动码设备支持、门状态传感器回传、与 Home Assistant 等平台联动" is generic roadmap language that doesn't arise from the product's actual discovery. Brief contains identical language (§愿景). Harmless convention, but not earned. *Fix:* Either remove or replace with a specific bet ("v2 的候选方向是 X,因为 Y 用户在访谈中提到了 Z").

## Strategic coherence — adequate

The PRD has a clear thesis: "手机变大门遥控器" by replacing the handheld remote with an ESP32 relay permanently installed at optimal RF range, controlled over the internet. Features follow this thesis cleanly: login + family sharing (FR-1–4) enables the "全家人" use case, device + button model (FR-5–6) maps to the physical remote, emission (FR-7–9) is the core action, learning (FR-10–13) is the setup path, and status (FR-14) provides confidence. The MVP scope is problem-solving kind — the thesis is "solve the three pain points (多带遥控器, 信号差, 没法远程)" and every FR traces to at least one of them.

The Success Metrics (SC-1–5, §9) validate the thesis rather than measuring activity: SC-1 (no physical remote), SC-2 (family can operate independently), SC-5 (no unauthorized access). These are outcome metrics, not vanity metrics. However, no counter-metrics are named — the PRD doesn't state what would constitute a failure of the thesis (e.g., "if family members still ask author to operate the door, SC-2 is failing even if the app is technically functional").

### Findings

- **medium** No counter-metrics (§9) — SC-1 through SC-5 are all positive outcome statements. A counter-metric like "家人仍依赖作者代为操作(SC-2 失败)" or "小程序安装后 7 日内未产生首次发射(SC-1 失败)" would tell the team when the thesis is falsified, not just when it succeeds. *Fix:* Add at least one counter-metric per SC, or a dedicated "what failure looks like" paragraph.

## Done-ness clarity — thin

This is the weakest dimension. Most FRs are phrased as descriptive statements of what the system does, not as testable conditions. An engineer reading this PRD would struggle to know when an FR is "done" without backfilling acceptance criteria.

Examples of vague FRs:
- FR-1 (§5.1): "用户通过微信授权登录小程序,获取身份" — describes the mechanism, not the outcome. What does "获取身份" mean? Is the user in a session? For how long?
- FR-9 (§5.3): "展示明确失败状态,不静默等待" — "明确" is subjective. What constitutes "明确"? A toast? A modal? A red icon?
- FR-16 (§5.7): "须有明确排队/反馈策略,不得静默拒绝" — "明确" again. The FR itself acknowledges this is deferred to architecture, but the PRD should state the product-level requirement (e.g., "用户应看到操作已排队,预计 X 秒内执行").
- FR-13 (§5.4): "展示明确错误" — same vagueness.

FRs that are adequately testable: FR-2 (invite code required, guest can't register — binary), FR-8 (回执展示 "已发送"/"发送失败" — specific UI states), FR-14 (展示在线/离线 — specific states).

NFRs fare better: NFR-1 (TLS + username/password — binary), NFR-3 (QoS1 — specific), NFR-4 (反馈止于 RF 发射成功 — explicit boundary), NFR-6 (单家庭、单设备、4 键位 — numeric).

### Findings

- **high** Most FRs lack testable acceptance criteria (§5.1–§5.7) — Of 16 FRs, only 4 (FR-2, FR-8, FR-14, FR-15) carry testable conditions. The rest are mechanism descriptions. This is a downstream blocker for story creation: a story author will need to invent acceptance criteria from scratch, risking misalignment with the PRD author's intent. *Fix:* For each FR, add at least one testable consequence in the form "当 X 时,系统应 Y" with measurable Y. Example for FR-1: "当用户首次打开小程序并完成微信授权后,系统应在 3 秒内展示大门控制界面;未授权用户应看到登录引导页,无法进入控制界面."
- **medium** "明确" used as a substitute for specificity (FR-9, FR-13, FR-16) — The word "明确" appears as the sole qualifier for error/feedback behavior in three FRs. Each needs a concrete signal: what UI element changes, what text appears, what timeout triggers it. *Fix:* Replace each "明确" with a specific UI state or behavior, even if the exact UI is left to UX design — e.g., "小程序应展示红色错误提示条,文字为「发送超时,请重试」,并恢复按钮可点击状态."

## Scope honesty — adequate

The PRD has a clear v1 inclusion/exclusion list (§10) that matches the brief exactly, with no silent scope creep. Non-Goals are explicit and would do real work for a reader who might assume otherwise (多设备, 操作历史, 定时, 门状态, 433 重放防护). The six Open Questions in §12 are substantive and tagged with their resolution owner (架构阶段 vs. PM 待定).

However, the PRD uses no `[ASSUMPTION]` tags and has no Assumptions Index. Several assumptions are implicit: that the existing MQTT topic contract won't change (§14 "MQTT 契约已定"), that CloudBase supports the needed persistent connection model (§7), that the WeChat mini-program ecosystem supports the required MQTT client behavior. These are reasonable assumptions, but they should be surfaced explicitly for the architecture phase.

### Findings

- **medium** No `[ASSUMPTION]` tags and no Assumptions Index — The PRD relies on several unstated assumptions (MQTT contract stability, CloudBase persistent connection capability, WeChat mini-program MQTT client behavior). These are reasonable but should be tagged so the architecture phase can verify them. *Fix:* Tag at least the three assumptions above with `[ASSUMPTION: ...]` in the body text and add an Assumptions Index at the end tracking all tagged assumptions.
- **low** OQ-6 framed as PM decision but touches brief scope boundary (§12 OQ-6) — The question "是否补发射记录落库" directly contradicts the brief's explicit exclusion of "操作历史/日志." This is a legitimate tension, but the PRD should acknowledge that resolving it in favor of recording would be a scope change from the brief, not just a PM decision. *Fix:* Add a note that OQ-6, if resolved as "补发射记录," would expand beyond the brief's v1 scope and requires explicit scope re-negotiation.

## Downstream usability — adequate

ID continuity is clean: FR-1 through FR-16 (contiguous, no gaps), NFR-1 through NFR-7 (contiguous), SC-1 through SC-5 (contiguous), OQ-1 through OQ-6 (contiguous). User journeys (A-D) have named protagonists (作者母亲, 作者本人) and carry context inline. Cross-references are limited but functional: the header references the brief by relative path, §8 references itself, §7 references bmad-architecture.

The critical gap is the absence of a Glossary. Domain nouns (设备, 键位, 信号, 家庭组, 管理员, 普通成员, 学习, 发射, 回执, 邀请码) are used consistently across the PRD, but without a centralized definition section, downstream consumers (architecture, UX, stories) must infer definitions from usage context. This is especially risky for a bilingual project (Chinese product terms, English technical terms like MQTT/QoS/PT2262).

### Findings

- **high** No Glossary (§ missing) — Domain nouns (设备, 键位, 信号, 家庭组, 管理员, 普通成员, 学习, 发射, 回执, 邀请码) are used consistently but never defined. A downstream architect or story author encountering "键位" for the first time must triangulate from context. *Fix:* Add a Glossary section defining each term with one sentence and its relationship to other terms. Example: "键位:设备上的一个逻辑按钮位置,对应一个物理遥控器按键。每个键位引用一个信号实体。v1 每个设备固定 4 个键位(开/关/停/单侧开)。"
- **medium** No cross-references between FRs and UJs (§5 vs §3.2) — The user journeys in §3.2 illustrate the product's value, but the FRs don't reference which journeys they enable. For example, FR-10–13 (learning) maps to Journey C, but this isn't stated. Downstream story creation benefits from knowing which FRs serve which user narrative. *Fix:* Add a brief mapping table or inline references (e.g., "FR-10 [→ 旅程 C]").

## Shape fit — strong

The PRD fits its product shape well. As a consumer product with multi-stakeholder family use, it has four named user journeys with protagonist context (§3.2) — these are load-bearing, not decorative. As a brownfield product, the existing-code references in §14 are accurate: the table maps each layer's current state and what changes, and the body text consistently distinguishes "existing" (ESP32 firmware, Python CLI, SQLite signals table) from "new" (WeChat mini-program, CloudBase). As a chain-top PRD (feeding UX → architecture → stories), it correctly defers implementation details to docs/ and architecture while keeping product-level decisions in the PRD body.

The PRD is not over-formalized — it has the right number of UJs for a family product (4, covering the main scenarios: daily use, remote use, setup, onboarding). It is not under-formalized — it has FRs, NFRs, SMs, and scope boundaries. The permission model (§3.3) is appropriately simple for a single-family product (admin vs. member, invite-code gate).

### Findings

- *None. This dimension is strong.*

## Mechanical notes

- **Glossary drift**: No glossary exists, so drift is not applicable. However, the term "回执" is used to mean both "MQTT acknowledgement" and "user-facing feedback" — this conflation should be clarified in a glossary.
- **ID continuity**: Clean. FR-1–16, NFR-1–7, SC-1–5, OQ-1–6. No gaps, duplicates, or unresolved cross-references.
- **Assumptions Index roundtrip**: Not applicable — no `[ASSUMPTION]` tags exist in the body, so no index to roundtrip.
- **UJ protagonist naming**: All four journeys have named protagonists (作者母亲, 作者本人, 作者/管理员). Journeys A and D both use the mother as protagonist, which is consistent.
- **Required sections present**: Executive summary, problem statement, target users, user journeys, solution architecture, functional requirements, non-functional requirements, success criteria, scope boundaries, risks, open questions, vision, brownfield relationship — all present for the agreed stakes and product type.
- **Cross-reference to brief**: The header references `../briefs/brief-signal-vault-2026-07-08/brief.md` by relative path. The brief file exists at that location.
- **Minor**: The PRD header says `source_brief` (singular) but the brief is a single file, which is correct.