# uw browser

**ur web, ur way**

uw browser is a Chromium-based browser for macOS, in development. It is built around three [main features](product.md#main-features): [automatic tab organization](product.md#automatic-tab-organization), [agent automation](product.md#agent-automation), and [integrations](product.md#integrations) such as a terminal tab.

## Status

[Verification status](../README.md#verification-status) records what has been built and tested. The [board](plans/roadmap.md#board) shows the state of each ticket.

Decisions marked agreed in [Product](product.md) are confirmed. The rest, and the build order, are proposals. The Chromium update process and the local model runtime still need validation or selection.

## Docs

### Start here

- [Product](product.md): the main features, the rest of the browser, and expected behavior.
- [Glossary](CONTEXT.md): product terminology.
- [Roadmap](plans/roadmap.md): build order, completion criteria, implementability estimates, and the ticket board.
- [Try the current build](try-uw.md): manual tests for the built app and its current limits.
- [Distribution plan](plans/distribution.md): previews on GitHub, Homebrew, signing, updates, problem reports, and the website.
- [ADR 0019: Sparkle updates uw behind Chromium's relaunch button](adr/0019-sparkle-updates-behind-chromiums-relaunch-button.md): why updates use Sparkle and not Chromium Updater.
- [ADR 0028: local builds are uw dev](adr/0028-local-builds-are-uw-dev.md): why a local build has its own app ID, name, profile, keys, and command.
- [ADR 0036: the owner's Mac mini builds and tests uw](adr/0036-the-owners-mac-mini-builds-and-tests-uw.md): why a 16 GB Mac mini builds, tests, and releases uw instead of a 64 GB laptop.
- [Help plan](plans/help.md): how-to pages at `uwbrowser.com/help`, which uw's agent and outside agents search over MCP.
- [ADR 0021: the agent reads Help from uwbrowser.com through a connector](adr/0021-the-agent-reads-help-from-uwbrowser-com-through-a-connector.md): why the agent reads the website's Help and not a copy in the app.
- [ADR 0022: uw catches one Help address to open a chat](adr/0022-uw-catches-one-help-address-to-open-a-chat.md): why Ask in uw is an ordinary link uw catches, and why it never sends.

### Automatic tab organization

- [Native tab tree plan](plans/native-tab-tree.md): tasks as native tab groups, page nesting, stages, and acceptance checks.
- [Automatic organization plan](plans/automatic-organization.md): the tab-filing loop, the decision model and language model, and acceptance checks.
- [Horse tab organization research](research/horse-tab-organization-research.md): documented tree behavior and open decisions for uw's nested organization.
- [Chromium tab API research](research/chromium-tab-api-research.md): reusable controls, integration points, and constraints at the pinned revision.
- [ADR 0001: classification requests include page excerpts](adr/0001-classification-requests-include-page-excerpts.md): why classification calls send a short readable-text excerpt.
- [ADR 0002: tasks are native tab groups](adr/0002-tasks-are-native-tab-groups.md): why uw stopped drawing its own task containers.
- [ADR 0003: a decision model sits beside the language model](adr/0003-decision-model-beside-the-language-model.md): which providers decide tab placement and how.
- [ADR 0010: the tab tree is saved in Chromium's session file](adr/0010-the-tab-tree-is-saved-in-chromiums-session-file.md): why the tree rides in Chromium's restore instead of a sidebar file of uw's own.
- [ADR 0035: no tab group is saved](adr/0035-no-tab-group-is-saved.md): why uw keeps no Chromium saved tab groups.

### Agent automation

- [Agent chats plan](plans/agent-chats.md): chats with a built-in agent, scheduled chats, approvals, releases, and stages.
- [uw command plan](plans/uw-command.md): the `uw` command for scripts, outside agents, and the terminal: chats with approvals in the terminal, connectors, and settings.
- [Tab tools plan](plans/tab-tools.md): tools that list, show, move, and close the user's tabs and rename tasks, for chats and the `uw` command, without reading the pages.
- [Agent memory plan](plans/agent-memory.md): what the agent keeps about the user across chats and the `uw` command, core memories and search, the memory check, and the memory page.
- [Context and cost plan](plans/context-and-cost.md): a chat's indicator of how full its context is and what it has cost, and the card behind it.
- [Agent engine spike](research/agent-engine-spike.md): uw drives Chromium's agent engine without Gemini's panel, and what it cannot do yet.
- [ADR 0006: the chat page is React with Fluid Functionalism](adr/0006-the-chat-page-is-react-with-fluid-functionalism.md): why one WebUI page is a React bundle built beside Chromium's own WebUI tooling.
- [ADR 0012: a command check judges the agent's terminal commands](adr/0012-a-command-check-judges-the-agents-terminal-commands.md): why a separate model call, which never sees page text, decides which of the agent's commands ask.
- [ADR 0013: each run of a scheduled chat is a subagent](adr/0013-each-run-of-a-scheduled-chat-is-a-subagent.md): why runs start fresh and add one message to one conversation.
- [ADR 0016: the uw command is TypeScript with Ink](adr/0016-the-uw-command-is-typescript-with-ink.md): why the shipped command carries its own Node and a React terminal interface.
- [ADR 0018: agent memory is a SQLite database per profile](adr/0018-agent-memory-is-a-sqlite-database-per-profile.md): why memory is searched instead of read whole, and why search is word matching.
- [ADR 0020: attached files are copies the agent reaches by path](adr/0020-attached-files-are-copies-the-agent-reaches-by-path.md): why the model reads a file and the agent's terminal gets a copy too, and why the copies sit beside the profiles.

### AI providers

- [AI providers plan](plans/ai-providers.md): providers saved once, the `uw://providers` page, and a model and effort picker in each chat.
- [Connectors plan](plans/connectors.md): MCP servers as connectors that give the agent tools, skills the user starts with `/`, and the `uw://ai` page.
- [Connect dialog plan](plans/connect-dialog.md): find a service, click Add, and sign in; recommended connectors, plugins with skills, and uw's own sign-in apps.
- [ADR 0014: uw signs in with its own apps, kept out of the repo](adr/0014-uw-signs-in-with-its-own-apps-kept-out-of-the-repo.md): why GitHub, Slack, and Google use apps registered for the user's org, with keys passed in at build time.
- [ADR 0023: uw signs in with a client file on uwbrowser.com when a server can't register it](adr/0023-uw-signs-in-with-a-client-file-on-uwbrowser-com-when-a-server-cant-register-it.md): why Home Assistant-style servers get a client ID that is a web address, and why only them.
- [ADR 0015: uw reads Claude's and OpenAI's plugin formats](adr/0015-uw-reads-claudes-and-openais-plugin-formats.md): why plugins come from those two directories and which parts uw takes.
- [ADR 0007: uw speaks three wire formats to language models](adr/0007-uw-speaks-three-wire-formats-to-language-models.md): chat completions, Anthropic Messages, and OpenAI Responses.
- [ADR 0008: uw reads what a model can do from models.dev](adr/0008-uw-reads-what-a-model-can-do-from-models-dev.md): tool calls and effort levels come from a public catalog, not from testing each model.
- [ADR 0025: uw asks a provider which models are decision models when its list does not say](adr/0025-uw-asks-a-provider-which-models-are-decision-models-when-its-list-does-not-say.md): why uw sends OpenAI's models one small request each, an exception to ADR 0008.

### Integrations

- [Terminal tab plan](plans/terminal-tab.md): a shell in a regular tab drawn by ghostty-web, the spike that comes first, stages, and acceptance checks.
- [Terminal spike](research/terminal-spike.md): what ghostty-web and a browser-started shell did in the two checks, and the gaps uw has to cover.
- [Native libghostty terminal research](research/native-libghostty-terminal.md): what a native Ghostty view would need and when to reopen it.
- [ADR 0004: the terminal draws with ghostty-web in a page](adr/0004-the-terminal-draws-with-ghostty-web.md): why a terminal tab is a page and not a native Ghostty view.

### Look and controls

- [Arc-style look plan](plans/arc-style-look.md): the tint and its text color rule, page card and the switch that turns off its margin, tab rows, favorites tiles, task folder rows, and the screenshot review.
- [Workspaces plan](plans/workspaces.md): Arc-style workspaces you swipe between, several to a profile, and pinned tabs shared by every window of a profile.
- [Speed and native feel plan](plans/speed-and-native-feel.md): what the overhaul covers, what is measured so far, and what comes first.
- [Shared tabs plan](plans/shared-tabs.md): a workspace's tabs in every window on it, one live page per tab, and windows that close no tabs.
- [Shared tabs spike](research/shared-tabs-spike.md): what copying a workspace's tabs into every window costs, and what the rest of Chromium sees.
- [ADR 0037: windows on a workspace share Chromium's tab list](adr/0037-windows-on-a-workspace-share-chromiums-tab-list.md): why the copies go, and what it costs at each Chromium update.
- [ADR 0024: a workspace's tabs show in every window](adr/0024-a-workspaces-tabs-show-in-every-window.md): why tabs belong to the workspace and not the window, and why each has one live page.
- [Themes plan](plans/themes.md): an Arc-style theme of up to three colors per profile, its picker, the mode for everything but the sidebar, Brightness down to black, a toolbar in each page's color, and glass.
- [Keyboard and mouse plan](plans/keyboard-and-mouse.md): menu bar entries and keys for every command, branch drags and collapse, mouse actions, and the sidebar as a keyboard tree.
- [Split view plan](plans/split-view.md): any number of panes split right or down as in a terminal, rearranged by dragging, and whole splits pinned as one.
- [ADR 0029: split views extend Chromium's split](adr/0029-split-views-extend-chromiums-split.md): why any number of panes is a patch to Chromium's two-tab split and not a pane layout of uw's own.
- [Little window plan](plans/little-window.md): Option+Cmd+N, from any app, opens a small temporary window with the command bar, as Arc's Little Arc does, and Cmd+O moves its page to the Scratchpad.
- [ADR 0033: a little window is a Chromium pop-up that looks like a regular window](adr/0033-a-little-window-is-a-chromium-pop-up-that-looks-like-a-regular-window.md): why a little window is not an ordinary window or a window of uw's own.
- [Page translation plan](plans/page-translation.md): Chrome's "Translate to English" back, run by an engine the user picks: this device, Google Cloud Translation, or an AI provider.
- [ADR 0034: the on-device translation engine runs in its own helper](adr/0034-the-on-device-translation-engine-runs-in-its-own-helper.md): why a signed Mac build loads Google's engine in uw Helper (Translate) and nowhere else.
- [Hidden sidebar plan](plans/hidden-sidebar.md): Cmd+S hides the sidebar, and it floats in over the page at the window's left edge, as in Arc.
- [Mini player plan](plans/mini-player.md): picture-in-picture videos dock at the bottom of the sidebar, float while uw is in the background, and stack, as in Arc. Sites' small windows dock as live windows, and the sidebar shows playback controls.
- [Sidebar menus plan](plans/sidebar-menus.md): the task menu and the Organize menu as uw cards, and naming a task on its row.
- [Scratchpad buttons plan](plans/scratchpad-buttons.md): Tidy files the Scratchpad's tabs into tasks with one request, and Clear closes them, as in Arc.
- [Command bar plan](plans/command-bar.md): one panel on Cmd+T and Cmd+L for commands, tasks, tabs, and the web, ranked by use, that can also send the typed text to a chat or a terminal.
- [Command bar spike](research/command-bar-spike.md): what the panel, the searchbox handler, and headless tests did, and the keyboard checks still open.
- [New tab page plan](plans/new-tab-page.md): uw's page in a blank tab, with a box to search or ask and the state of uw's features, replacing Chromium's.
- [ADR 0005: the command bar replaces typing in the address bar](adr/0005-the-command-bar-replaces-typing-in-the-address-bar.md): why Cmd+T, Cmd+L, and the address open uw's own panel.
- [ADR 0011: uw keeps its own key list](adr/0011-uw-keeps-its-own-key-list.md): why keys are changed in uw's settings and not through macOS App Shortcuts.
- [ADR 0032: uw's keys say their scope with the second modifier](adr/0032-uws-keys-say-their-scope-with-the-second-modifier.md): why Option+Cmd keys act on a tab and the tabs under it, Ctrl+Cmd keys on its task, and what they are on Windows.
- [ADR 0017: the theme's light or dark rides in Chromium's color key](adr/0017-the-themes-light-or-dark-rides-in-chromiums-color-key.md): why page mode drives all of Chromium's colors and the sidebar keeps its own. Replaced by ADR 0030.
- [Arc pinned tabs research](research/arc-pinned-tabs-research.md): Favorites, home URLs, reset behavior, and the limits of documented cross-window sharing.
- [Logo](logo.md): the mark, its colors and files, and what is still undecided.

### Privacy

- [Google requests plan](plans/google-requests.md): every request Chromium makes to Google in uw, which ones uw stops, which it keeps and why, and the Google check that catches new ones.

### Building

- [Building and using Chromium](../README.md#build-host-requirements): setup, build and run commands, CI, and verification status.
- [Architecture](architecture.md): technical direction and decisions still to make.
- [Chromium code organization research](research/chromium-organization-research.md): Brave and Helium source layouts, patch workflows, and maintenance tradeoffs.
- [Chromium customization layouts](research/chromium-customization-layouts.md): an earlier, shorter pass over the same Brave and Helium layouts.
- [Windows plan](plans/windows.md): Windows uw, cross-built on Linux and installed with Chromium's own installer, and what the first preview leaves out.
- [ADR 0026: Windows uw updates with a fetcher of its own behind Chromium's relaunch button](adr/0026-windows-uw-updates-with-a-fetcher-of-its-own-behind-chromiums-relaunch-button.md): why not WinSparkle, Velopack, or Chromium Updater.
- [ADR 0027: Windows uw numbers its releases from Chromium's version](adr/0027-windows-uw-numbers-its-releases-from-chromiums-version.md): why Windows releases are 153.0.8010.5301 and not 0.1.1.
- [ADR 0030: the theme's light or dark comes from its colors](adr/0030-the-themes-light-or-dark-comes-from-its-colors.md): why the theme's light or dark comes from its colors. Replaced in part by ADR 0031.
- [ADR 0031: only the sidebar takes the theme](adr/0031-only-the-sidebar-takes-the-theme.md): why the mode sets pages, menus, and panels, and the sidebar keeps the theme's colors.
- [Windows port audit](research/windows-port-audit.md): what is Mac-only in uw's tooling, code, and patches, and the Windows options for building, signing, installing, and updating.
