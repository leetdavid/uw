# The owner's Mac mini builds and tests uw

Until 2026-11-27 the owner's laptop, an Apple M1 Max with 64 GB, did all of uw's Mac work: the shared dev build, the checks build, releases, and the window-tests VM. Its disk was 95% full. We moved all of it to the owner's Mac mini, an Apple M4 with 16 GB, which has a 4 TB drive for the checkouts, Xcode, and the VM. Sessions run on the mini too, so source never has to be copied between machines. To try uw dev, the owner copies it to the laptop. Windows still builds on the owner's Linux workstation.

Considered options: moving only releases (rejected: two Macs to keep set up), and editing on the laptop while the mini builds (rejected: every change needs copying to the mini and the lock needs to work across machines).

Consequences: the mini has a quarter of the laptop's memory and runs other work, so builds run with fewer jobs and give way to that work, and a full rebuild takes longer. The window-tests VM has 4 GB and runs only while no build does. Releases still need the screen unlocked for notarization, now on the mini over Screen Sharing. The mini runs the same macOS and Xcode that releases were built with on the laptop.
