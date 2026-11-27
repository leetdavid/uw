# Architecture

The fixed direction and current implementation are distinguished from proposed feature organization below.

## Fixed direction

Chromium is the browser engine. The product needs control over the browser interface, tabs, downloads, privacy, and automation.

The current implementation customizes Chromium source through a small, reviewed patch set. It uses Chromium's browser interface and native Views tabs. Validate extension support, filtering hooks, resource use, and the security-update workload before expanding the changes.

## Build foundation

The initial upstream build passed on Apple Silicon. The wrapper now applies uw customizations before compiling `uw.app` with Chromium's build tools. Commands, current scope, and verification status live in the [root README](../README.md#customizing-chromium).

## Code organization

Use one product repository and an ignored Chromium checkout. Keep Chromium integration edits in `chromium/patches/`, with pins and GN arguments alongside them. Product C++ lives in tracked `browser/` and `components/` directories; preparation links those into `src/uw/` after applying the patch series. `scripts/` owns TypeScript build orchestration; `tests/` tests that tooling. The [preparation workflow](../README.md#customizing-chromium) defines how the checkout is assembled.

This combines Brave's use of ordinary product source with Helium's explicit patch ordering. [The source comparison](research/chromium-organization-research.md#main-comparison) records their actual mechanisms and maintenance costs.

As substantial product code arrives, add directories for real implementations:

| Proposed directory | What belongs there |
| --- | --- |
| `browser/<feature>/` | Profile lifetime, preference registration, and integration with browser tabs, downloads, or windows. Native Views code belongs under `browser/ui/views/<feature>/`. |
| `components/<feature>/` | Feature logic behind a small interface, with its own GN target and colocated tests. Use Chromium types where useful; avoid dependencies on `//chrome/browser`. |
| `resources/<feature>/` | Product-owned WebUI TypeScript, HTML, and styles when a feature needs WebUI. The chat page is a React app in `resources/uw_chat/app`, a pnpm workspace package; see [ADR 0006](adr/0006-the-chat-page-is-react-with-fluid-functionalism.md). |
| `command/` | The [`uw` command](plans/uw-command.md), a pnpm workspace package in TypeScript with Ink, built into one binary that ships inside uw.app; see [ADR 0016](adr/0016-the-uw-command-is-typescript-with-ink.md). |

Keep substantial new C++ in ordinary files. Preparation exposes it at Chromium's `src/uw`, with narrow GN patches wiring explicit targets into the browser. The [manual tab-tree slice](plans/native-tab-tree.md) is the first consumer of this mapping. The links are a build-time view, not a second source of truth.

Organize by feature within those directories. For example, page-watch scheduling, comparison, and history should sit behind one module interface; browser integration supplies the profile and page access. Put tests beside that implementation. Keep `//chrome/browser` dependencies in the browser integration code so feature targets can be tested independently.

Avoid whole-file Chromium replacements, macro-based source interception, and a general rewrite engine until a concrete integration requires them. Keep platform conditions and packaging in this repository while macOS is the only target.

Implementability: **7/10** for this organization including ongoing Chromium updates, using the [roadmap convention](plans/roadmap.md#implementability-estimates). A successful version-bump trial is still needed to measure maintenance cost.

### Native lifetime rules

These rules come from fixed native crashes. They apply to every uw customization:

- Never change `TabStripModel` from inside its observer notifications. The model holds a reentrancy guard while notifying, so post a task and move tabs there.
- Never add a view to a Chromium tab container and remove it later. The animating layout manager caches raw pointers to laid-out children. A uw view inside one of those containers is created with its host and dies with it; show and hide it instead.
- Never keep an unowned pointer to an object owned by a dialog, bubble, or host view. Look it up from the owning model while that model is alive.

uw is built twice, as Chrome is. Agreed on 2026-11-24 (T402).

- The browser people use, `out/uw` and every preview, turns Chromium's `DCHECK` and dangling-pointer checks off, as official Chrome builds do. With them on, real sites crashed tabs on checks in Chromium's own code: nine crashes in two days of use, none in uw's code. chatgpt.com was one of them. Decided on 2026-10-13. Chromium's dump-only checks also only dump there, as in Chrome; see [Build flags](plans/distribution.md#build-flags).
- The checks build, `out/uw-checks`, turns both back on, and with them a dump-only check is fatal again. Only tests run in it, so a test fails where a rule is broken. `build --checks` and `verify --checks` use it.

`CHECK` stays on in both. Treat a crash on one as the safeguard working: fix the lifetime instead of silencing the check. Tests run in both builds: the checks build stops on a broken rule where it happens, and `out/uw` shows what only the browser people use does, such as timing. The owner chose both on 2026-11-27, to catch the most.

## Native tab tree

A task is a native Chromium tab group. uw adds page tabs nested under their parent page, the Scratchpad label, the Organize button, and the organizer. See [ADR 0002](adr/0002-tasks-are-native-tab-groups.md) and the [approved plan](plans/native-tab-tree.md). The [pinned-source investigation](research/chromium-tab-api-research.md) identifies the Chromium controls this reuses.

Keep the rules in `components/tab_organization/page_tree`, separate from views, so they are tested without driving the interface. The window-owned controller mirrors `TabStripModel` into a page tree and applies changes back through Chromium's tab-group and move calls.

The [organization controls](product.md#organization-controls) use a button menu in the tab sidebar. Route it and the tab context menu through the same controller. Keep organization undo distinct from the page's ordinary text-editing undo.

The organization pause is global. It supports one hour, until next launch, and indefinite durations. Each window's automatic organization must honor the same pause state, while manual commands remain window-scoped.

## Terminal

A [terminal tab](CONTEXT.md#language) is a `uw://terminal` page drawn by ghostty-web. A shell host in the browser process runs the shell, and every byte to the shell passes through one function there. See [ADR 0004](adr/0004-the-terminal-draws-with-ghostty-web.md) and the [plan](plans/terminal-tab.md). The shell host and the page are built. The plan's later stages wait for approval.

## Shared pinned tabs

The [pinned-tab requirements](product.md#pinned-tabs) include a continuing live page session across windows. Sharing icon order and saved URLs alone does not satisfy that requirement. Arc's [documentation](research/arc-pinned-tabs-research.md) does not establish the Chromium ownership or presentation mechanism to reuse.

Implement the [confirmed pin interactions](product.md#pinned-tabs). A live pin transfers to the window that selects it; the previous window renders an inactive pinned view. Closing its owning window detaches the live session without discarding it. Sessions remain alive when the final window closes while uw runs. Navigation within the pin's scheme and registrable domain stays in the pin; off-site links use temporary Peek previews. Home replacement and manual home editing have different navigation behavior. Unpinning removes the shared pin and makes the live page a regular tab in its current window. Every launch restores pins with the regular session. Trial transfer, detachment, retention without a window, focus, navigation, previews, in-progress forms, media, resetting, home edits, unpinning, and restoration in Chromium. The prototype must show continuity when a pin transfers between windows, its owning window closes, and a new window opens after all others close. The existing window-local tab-tree proposal does not establish those capabilities.

Chromium already moves a live tab between two windows of one profile when the user drags it across, through `TabStripModel::DetachTabAtForInsertion` and `InsertDetachedTabAt`, and the page keeps its state. The transfer can reuse that. Chromium has no tab without a live page, so the inactive pinned view needs its own drawing, and a page kept alive with no window needs an owner outside any window and a keep-alive on its profile. The [workspaces plan](plans/workspaces.md) shares the pin list first (T129) and the live page last (T133).

## Workspaces

A [workspace](CONTEXT.md#language) belongs to one profile, and a Chromium window belongs to one profile for its whole life (`BrowserWindowInterface::GetProfile`). A tab cannot change profile (`TabModel` checks it), and tabs only drag between windows of the same profile. So switching workspace swaps the window for a hidden partner window, per [ADR 0009](adr/0009-switching-workspace-swaps-the-window.md). The switcher lists every profile's workspaces, so the workspace list lives in local state, not in a profile. Each window saves its workspace with the session. See the [workspaces plan](plans/workspaces.md).

## Proposed responsibilities

These describe responsibilities, not a required package or service layout.

| Area | Responsibility |
| --- | --- |
| Chromium integration | Rendering, navigation, browser processes, sandboxing, networking, downloads, and extension execution. |
| Browser interface | Browsing controls, vertical tabs, tab groups, and session restoration. |
| AI execution | Managed model downloads and inference, Ollama, remote provider adapters, capability checks, cancellation, and resource limits. |
| Automation | Watch schedules, page capture, comparisons, result history, and notifications. |
| Extension generation | Coding-tool connections, generated source, trial runs, installation, and version rollback. |
| Local state | Browser settings, watch definitions, extension records, and user preferences. Secrets belong in the OS credential store. |

## Performance

Run model inference and background page checks outside the UI process. Limit the concurrency of background work, prioritize foreground browsing, and release idle model resources. Chats the user starts are their own requests and have no cap; see [agent chats](plans/agent-chats.md#agreed-scope). Do not keep every watched page open between runs.

Establish a stock Chromium baseline on the same hardware and test pages. Measure startup, tab switching, active and suspended-tab memory, idle CPU, and energy use. Repeat with local inference and scheduled chats running.

Tab classification has an [agreed latency budget](product.md#organization-latency). Define its measurement conditions and benchmark the actual pipeline. Set other performance budgets after the first baseline, and record test conditions.

Tab moves have a budget, agreed on 2026-11-24: each step of a tab drag in the sidebar, and each repeat of a held keyboard move, finishes its main-thread work within 8.3 ms, one frame at 120 Hz. The conditions are the owner's: a 14-inch MacBook Pro at 120 Hz, with uw's usual 25 windows, 16 of them browser windows on several workspaces. See [Smooth moves](plans/native-tab-tree.md#smooth-moves) for how it is measured.

## Tab organization models

Settings hold an optional decision model and a language model. See [ADR 0003](adr/0003-decision-model-beside-the-language-model.md) and the [approved plan](plans/automatic-organization.md).

| Connection | Providers | Wire format |
| --- | --- | --- |
| Decision model | Jev (TypeSafe), or OpenRouter | `POST <base>/systemone` |
| Decision model | OpenAI Decisions API, Vercel AI Gateway, or a compatible endpoint | `POST <base>/decisions` |
| Language model | Ollama, or an OpenAI-compatible endpoint | `POST <base>/chat/completions` |

Since T77, each model is picked from the providers the user saves once on `uw://providers`. Since T78, a language model gets its requests in its provider's format: chat completions, Anthropic Messages, or OpenAI Responses. See the [AI providers plan](plans/ai-providers.md) and [ADR 0007](adr/0007-uw-speaks-three-wire-formats-to-language-models.md). Since T265, a decision model menu lists only models that make decisions: as the provider's list says, or as uw learned by asking each model once, per [ADR 0025](adr/0025-uw-asks-a-provider-which-models-are-decision-models-when-its-list-does-not-say.md). `DecisionProbes` in `browser/ai_providers/` keeps those answers. Since T387, `RemoteModelClient` sends every model request as `uw/<version>`, and sends OpenCode Go the `session` of its `AiConnectionConfig` as `x-opencode-session`: a chat's id, a run's own, or a new one per request. A preset in the format "Each model's own" reads each model's format from its own catalog entry. Since T389, a Codex provider signs in with OpenAI's sign-in for apps in a tab (`PlanSignIn`), keeps the session in Keychain, and `RemoteModelClient` takes a fresh access token from `PlanTokens` before each request and reads the streamed answer to its end.

The [quick-choice model](CONTEXT.md#language) picks one option: an existing task, a new task, or the Scratchpad. It is a decision model, or since T266 a language model the user picked for it. The language model names a new task. When one language model does both, it does them in one call.

Apply results asynchronously and check them against current tab state, so a late response never overrides a manual action or a newer navigation. A result needs the [agreed confidence](plans/automatic-organization.md#agreed-scope) to move anything.

The request and response shapes were taken from the providers' public documentation on 2026-10-11. On 2026-10-12 TypeSafe's live API answered uw's System One validation request in that shape, and listed its models as `models[].name`. The OpenAI Decisions API has not been called. Measure accuracy, confidence calibration, and latency on the target Mac before relying on any provider's published claims. The [200 ms budget](product.md#organization-latency) remains a future milestone.

## Data and execution

Keep browser state and automation history local by default. Send only the context needed for the configured remote operation.

Treat page content as input, not authority to change browser permissions or execute commands. Run generated extensions with declared site access and Chromium's permission boundaries. Keep the browser sandbox enabled.

A terminal tab takes text only from the user. Commands from any other source are a [later stage](plans/terminal-tab.md#later-stages) and need the user's approval, so page content carries no authority there either.

Ad blocking needs integration-level evaluation. Do not assume a particular extension API can provide the required filtering behavior.

## Open decisions

| Decision | What must be resolved |
| --- | --- |
| Chromium updates | Patch repair cost across a version bump, extension compatibility, and time to ship security updates. |
| Platform support | Hardware requirements and packaging for the [initial platform](product.md#minimum-usable-version), plus support for later platforms. |
| Managed local AI | Runtime, model licenses, hardware fit, download source, integrity checks, and model updates. |
| Tab organization models | Call each provider live, check its data handling, then measure task accuracy, confidence calibration, and context-to-placement latency. |
| Tab hierarchy | Keeping page nesting consistent with native drags, stable identities during branch moves, and persistence. |
| Shared pins | Shared live-page presentation and reset, unpin, and window-shutdown behavior. |
| Background scheduling | Scheduler integration with the [agreed app lifecycle and catch-up behavior](product.md#scheduled-chats), plus daylight-saving handling. |
| Watch sessions | How checks reuse the user's existing browser session while following the [agreed sign-in behavior](product.md#scheduled-chats). |
| Coding-tool connections | Supported integration methods, credentials, and how tools return extension artifacts. |
| Performance budgets | Validate the agreed context-to-placement deadline on reference hardware, define representative input sizes and task counts, and settle cold-start expectations and acceptable overhead versus stock Chromium. |

Resolve these through small, measured trials before expanding the implementation.
