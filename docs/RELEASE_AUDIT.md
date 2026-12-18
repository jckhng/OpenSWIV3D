# Source and release audit

## Alpha.11 prerelease checks

The Windows SDL2 and Win32 suites passed 22 and 21 tests respectively.
The hidden OpenGL tests matched the software colour and depth reference
in all 17 original and 25 Assault missions. Short practice runs covered
all three gameplay modes. Compatibility checks covered 30 alpha.10 saves
and six replays. Four damaged replay samples were rejected.

At 1280×720 with Enhanced Plus, the Windows SDL2 presentation test averaged
58.5 FPS across four scenes on a 75 Hz desktop with an RTX 4080. One of
3,720 measured intervals exceeded 33.3 ms. We observed a hitch around
30 seconds after startup. The hidden window measures swap returns only.
Visible display pacing, a clean Windows installation, physical controllers,
handheld hardware and uninterrupted campaign play remain open checks.

The release excludes original game files, personal profiles, private
configuration, captures and the handheld test kit. The Windows archives
include the decoder source and notices. The SDL2 build includes its license.

## Alpha.10 prerelease checks

The prerelease supports both single-player campaigns listed in
[Install](INSTALL.md#check-a-game-directory). Headless checks with the
Windows SDL2 and Win32 players covered replay verification on all 42
missions across both editions. Controlled checkpoints covered Continue,
defeat, retry and mission transitions in the eight additional Assault
missions. Original DOS captures were used to compare First Contact,
vehicle exchanges, final boss movement, scoring and the results transition.

The Windows SDL2 and Win32 suites passed 22 and 21 tests respectively.
Injected input covered keyboard and controller navigation in both editions.
The campaign checks use staged encounters and shortened waits. A full
unassisted campaign, physical controller and clean Windows installation
remain separate playtests.

## Alpha.9 release scope

The Windows x64 packages use a static Microsoft C/C++ runtime for the player
and decoder. The SDL2 package includes SDL2 2.32.10 and its license alongside
the OpenGL and software launchers. The Win32 package uses software rendering.
Alpha.9 shipped with experimental support for the 25-mission Assault campaign.

For each release, verify the archive hashes and contents, check executable
and DLL imports, and compare the source ZIP with the checkout. Keep game
data, local settings and test profiles separate. Follow TESTING.md on a clean
Windows installation. Checks with an isolated profile on a development PC
leave that verification pending.

## Alpha.7 follow-up

The alpha.7 candidate incorporates private frontend/mission handler extraction
and typed controller defaults, with additional synthetic regressions. Its
packaging checks cover independent source builds, explicit archive allowlists,
embedded local paths, declared license files and corresponding decoder source.

Packaged headless checks cover normal starting inventory, save/reload, a
declared compatible later-mission Continue checkpoint and death/retry. Earned
normal-inventory mission clearance is pending a successful gameplay recording.
Physical input and clean-Windows checks retain their documented scope.

The sections below record the alpha.6 source and license review.

## Privacy scope

The review covers the tracked source, all reachable Git commit/tag/tree/blob
objects and the prepared source/Windows ZIP contents. Checks include original
resources, captures, local configuration filenames, personal filesystem paths,
private keys, common service-token formats and authenticated URLs. Private
reference-work, build and packaging directories are ignored by Git and excluded
from the package inputs.

The initial unpublished commit and tag contained a personal email address.
The owner approved `jckhng@users.noreply.github.com`. Author, committer and tagger
metadata now use that identity, and the release index/checksum bindings were
refreshed. Private local backup/reflog storage is outside the reviewed public
Git references. The scan reports no remaining findings in its declared scope.
Pattern scans provide bounded detection and need manual review of new files.

## License inventory

| Material | Terms and review |
| --- | --- |
| Project-authored source/documentation | MIT, with OpenSWIV3D and dos-re-harness copyright notices in LICENSE |
| libsmacker | LGPL 2.1 or later, pinned upstream revision, original copyright/license headers, dated modification notice and COPYING |
| MSVC C++ standard library in Windows object code | Apache 2.0 with LLVM exception. The exception addresses embedded compiled portions |
| Microsoft compiler/runtime components | Distribution is governed by the applicable toolchain terms. The alpha uses the Release static runtime |
| Original resources and recovered behavior | Original game resources are user-supplied. NOTICE identifies recovered behavior constants and numerical tables |

The MIT text matches the standard grant and warranty terms with project
attribution. [OSI MIT text](https://opensource.org/license/mit)

The decoder's headers and COPYING match the pinned upstream revision. Its
documented local changes cover palette handling and logical diagnostic names.
The source/runtime packages include matching decoder source, change notes and
the license. The Windows package supplies a standalone decoder CMake build.
A separate DLL rebuild/replacement check passes. The application uses a runtime
DLL import, and its MIT terms permit user modification and debugging.
[libsmacker upstream](https://github.com/JonnyH/libsmacker/tree/ae8d4c9ec07b24d43ccff184d6e512bae793dfd1)

The original user-supplied credit pages display copyright notices. The audit
found that the native runtime lacked a libsmacker copyright/license reference.
The native window title now includes Greg Kennedy's copyright, LGPL version
and a pointer to NOTICE.md, which identifies the included COPYING file.
A regression captures the production window creation title through mocked
Win32 calls. LGPL 2.1 section 6 contains the runtime-notice and shared-library
conditions. [GNU LGPL 2.1](https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html)

The installed C++ standard-library header identifies Apache 2.0 with LLVM
exception. Microsoft's published license describes the compiled-object
exception. Compiler installation or publisher license entitlements are outside
this source-file audit. [MSVC STL license](https://github.com/microsoft/STL/blob/vs-2022-17.14/LICENSE.txt), [Microsoft redistribution terms](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution)

Recovered material includes the 256-vector combat jitter sequence, weapon
patterns and numerical device/timing models. These have functional provenance
from original observation and analysis. This review establishes their presence
and declared purpose. It does not establish blanket ownership or legal clearance
for every recovered value or translated expression. Copyright treatment of
functional aspects and protected expression requires a fact-specific assessment.
[US Copyright Office Circular 61](https://www.copyright.gov/circs/circ61.pdf)

## Cleanup assessment

The implementation has roughly 23,000 C/C++ lines including tests and the
vendored decoder. Existing modules separate assets, frontend, mission/combat,
rendering, audio and native adapters. A broad architectural rewrite has little
release benefit compared with the outstanding interactive checks in CHANGELOG.

Useful subsequent work is incremental.

1. Extract phase-specific private handlers from `Frontend::Impl::press` in
   `src/frontend.cpp`. Keep menu poll, key ownership, clock and save ordering
   covered by retained regressions.
2. Decompose the approximately 290-line mission setup dispatcher in
   `src/mission.cpp` into bounded command handlers on the same owner. Preserve
   actor allocation, parent references and initialization order.
3. Consolidate arithmetic/parsing helpers only after checking each caller's
   signedness, overflow and truncation contract. Existing flight/combat helpers
   use different overflow handling.
4. Address existing compiler warnings through small verified changes. Keep the
   vendored decoder's upstream diff and attribution easy to inspect.

The pre-alpha changes are the identity/privacy correction and runtime library
notice. Broader cleanup can follow tester feedback and additional control tests.
