# ADR-0011: Windows installer, in-place updates and default PDF reader

- **Status:** Accepted (2026-12-05, with the owner's N5 acceptance; released in `2.0.0-beta.3`)
- **Date:** 2026-11-30
- **Checkpoint:** N5 release (`v2.0.0-beta.3`); moved forward from N11 by the owner

## Context

Until beta.2, Atlas shipped only as a zip to unpack. The owner asked on
2026-11-30 that the N5 beta release, and every stage release after it, ship:

1. an installation `.exe` that installs Atlas for anyone on Windows;
2. updates that install over the previous version instead of a reinstall;
3. a choice during installation to make Atlas the PDF reader, with Atlas
   listed in Settings → Apps (installed apps) and Default apps with its details;
4. a button inside Atlas, offered when it starts for the first time, that makes
   Atlas the default reader.

The owner also set the rule that installers and releases are built **only when
a stage ends** (N5, N6, …) or when a review build is asked for, never per step.

Constraints that shape the answer:

- **Windows does not let a program make itself the default.** Since Windows 8
  the user must confirm the choice in Settings. A program can register itself
  as a candidate and open the right Settings page; it cannot pick for the user.
- Atlas is **offline by default** (PLAN §1). An update check sends a request
  to GitHub, so it must be asked for.
- Uninstalling must never delete books, research, bookmarks or backups (PLAN
  §4.10). The profile lives in `%APPDATA%\Atlas Reader\Atlas Reader Native`,
  outside the program folder.
- DerekSol has no code-signing certificate yet (N11). Unsigned installers make
  Windows SmartScreen warn "unrecognized app" until one exists.

## Decision

### Installer: Inno Setup 6

The installer is built with **Inno Setup 6** (`installer/atlas-reader.iss`),
a build-time tool only: nothing of it ships except its small setup stub inside
the installer itself (Inno Setup licence: free, commercial use allowed). It was
chosen over WiX/MSI because a per-user install without administrator rights,
in-place upgrade, Restart Manager integration and Default-apps registration
are each a few lines, and the result is a single `.exe` people expect.

- **Fixed AppId** `{E2170307-521C-4CB3-ABDA-68CEB6666BAE}`. Never change it:
  Windows and Inno find the earlier installation by it, which is what makes a
  new installer an **update in place** (same folder, Start-menu entry and
  settings; running Atlas is closed through Restart Manager first).
- **Per-user by default**, in `%LOCALAPPDATA%\Programs\Atlas Reader`, with no
  administrator prompt. The first page offers "Install for all users" (needs
  administrator rights) for shared PCs.
- **Installed apps entry** with publisher DerekSol, `https://dereksol.com`,
  support address, version, icon and size; uninstall from Settings → Apps.
- **Registration as a PDF reader** (in the install's registry hive, HKCU or
  HKLM): ProgID `AtlasReader.PDF`; `.pdf\OpenWithProgids`; the application's
  `SupportedTypes`; ProgID `AtlasReader.Comments` with the same for `.fdf` and
  `.xfdf` (since N6.R); `Capabilities` under `Software\DerekSol\Atlas Reader` and
  an entry in `RegisteredApplications`. Atlas then appears in Default apps and
  in "Open with". The installer never writes the user's choice (`UserChoice`).
- **"Make Atlas Reader my PDF reader"** is a task on the last page, ticked by
  default. When ticked, setup opens Settings at Atlas's Default-apps page
  (`ms-settings:defaultapps?registeredAppUser=Atlas Reader`, or
  `registeredAppMachine` for all-users installs) so one click confirms it.
- **Uninstall** removes only what setup installed and the registry entries
  above. The profile folder, libraries, bookmarks and backups stay.
- **Version** of the installer and its file name follow the app:
  `atlas-reader-<version>-setup-x64.exe`, with a `.sha256` file beside it.
- Signing: a `SignTool` hook is present but unused until DerekSol's
  certificate arrives (N11). Release notes say SmartScreen will warn.

### Inside Atlas

- **Default PDF reader** (`src/app/platform/WindowsIntegration.*`): asks
  Windows (`IApplicationAssociationRegistration::QueryCurrentDefault`, effective
  level) whether `.pdf` opens with `AtlasReader.PDF`. The button opens the same
  Settings page as the installer. A portable copy (not registered with
  Windows) says that the installer is needed for this instead of a button.
- **First start**: a welcome dialog offers *Set as default PDF reader* and
  *Check for updates automatically* (off until chosen). It is shown once;
  both choices stay in Preferences → General.
- **One window**: a second start (double-clicking another PDF) hands its files
  to the running Atlas through a per-user local socket (Qt Network) and quits;
  the running window opens them as tabs and comes to the front.

### Updates

- **Every 3 days by default (owner, 2026-12-06; was manual by default).** The
  user picks Every day, Every 3 days, Every week or Never on first start and in
  Preferences → General; nothing is requested before that first choice is
  seen. Help → *Check for Updates* always asks once. A profile from beta.3,
  where the switch was off unless turned on, moves to Every 3 days (to Every
  day where it had been turned on).
- An installed copy can only learn of an update when it checks. Copies of
  beta.3 that never turned checking on see `beta.3.1` when *Check for Updates*
  is pressed; from `beta.3.1` on, the default check reaches them.
- A corrective build is `2.0.0-beta.N.M`: it outranks `beta.N` by SemVer, where
  `+M` build metadata would be ignored and never offered.
- The only request is `GET https://api.github.com/repos/AbubakarYasir/Atlas-Reader/releases`
  with a `User-Agent: AtlasReader/<version>` header. No identifiers, no library
  or document information.
- The newest release whose version is greater by SemVer precedence is offered
  (pre-releases included while Atlas is in beta). A version the user chose to
  skip is not offered again until a newer one appears.
- *Download and Install* downloads the release's setup `.exe` and its
  `.sha256` to the temporary folder, refuses to run it unless the SHA-256
  matches, then starts it with `/SILENT /SUPPRESSMSGBOXES /NORESTART` and quits
  Atlas. Setup updates in place and starts Atlas again.
- The SHA-256 protects against a damaged or partial download, not against a
  compromised release; code signing (N11) adds that. The dialog links to the
  release notes.
- Portable copies get *Open Download Page* instead of installing.

### Updates without a word (owner, 2026-12-22)

"These updates btw should happen silently … in the bg." This replaces the update window
that opened by itself.

- An automatic check that finds a newer version downloads its setup at low priority,
  checks the SHA-256 and keeps it. Nothing is shown. A connection that Windows marks
  as metered is not used.
- When Atlas is closed, the setup is hashed again and started as the last thing Atlas
  does, with `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /NOLAUNCH=1`. Atlas stays closed.
  *Restart to Update* in the Check for Updates window does it at once and opens Atlas again.
- Not when Windows is shutting down: the setup would be cut off. It is still there the
  next time, and is not downloaded twice.
- A version whose setup was started once and did not take is not started by itself again.
- Atlas started while a silent setup runs leaves the files it was asked to open in
  `open-after-update.txt` in the profile and ends; setup sees the note and opens Atlas.
  A note older than a minute means setup is stuck, and Atlas starts.
- **Copies installed for all users** need an administrator, and Windows asks. That question
  never comes out of nowhere: the setup is downloaded, one short message says that it is
  ready, and *Restart to Update* brings the question. A service that updates with full
  rights would remove it, but not while setups are unsigned.
- **Portable copies** download nothing; one short message names the new version.
- Preferences → Updates has the three choices Foxit has: install updates automatically
  (the default), download and let me choose, do not look. How often stays there too.
- Risk accepted until N11: a setup that runs without a question is only as safe as the
  GitHub account that publishes it. The SHA-256 comes from the same place. When the
  certificate exists, Atlas must check the signature of the setup before running it.

### Release rule

The installer is compiled in CI only on `main`, on version tags and on
review builds asked for by workflow dispatch, never on ordinary pushes.

## Consequences

- PLAN §1 "no update checks in 2.0" becomes "no update check without the
  user asking or turning on automatic checks" (decision log 2026-11-30).
- Atlas links Qt Network (Qt module already in the pinned kit; no new
  third-party library). Inno Setup joins DEPENDENCIES.md as a build tool.
- N11 keeps signing, the qualification of upgrades from every earlier beta,
  and SBOM/notices; its installer item is now "qualify", not "choose".
- Changing the AppId, the ProgID or the registry key paths breaks upgrades and
  Default-apps choices; each needs a new ADR.

## Alternatives considered

- **WiX / MSI**: better for managed company deployment, heavier to author,
  needs administrator rights for the common per-machine path. Revisit if
  organisations ask for MSI.
- **MSIX**: clean install and updates, but sandboxed file access and Store or
  certificate requirements do not fit a reader that opens any folder.
- **Silent default change** (writing `UserChoice`): Windows rejects it with a
  hash check and treats it as hijacking. Not done.
- **Automatic checks on by default**: conflicts with offline by default.
