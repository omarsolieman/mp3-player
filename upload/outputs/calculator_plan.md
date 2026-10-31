# Calculator App Plan — High Level

Goal: Add a minimal calculator UI that can do simple addition/subtraction and display results.

Phases

1) Recon & discovery (safety first)
- Identify CPU/ABI and available runtime functions (draw text, button handling, event loop).
- Map menu handler dispatch table fully for target language block and confirm how handlers are called (arguments, return behavior).
- Locate memory regions for UI state and event loop.

2) Prototype by reuse
- Pick an existing simple page handler (e.g., a settings or info page) and instrument it to accept input (repurpose it as calculator UI).
- Create patched strings for button labels and title to test UI placement.

3) Implement calculator logic
- Implement as a small function in free flash that interacts with existing UI primitives:
  - draw text, draw keypad, read keypress (or reuse button handling callbacks)
  - perform integer arithmetic
  - display result

4) Integration and safety
- Ensure original handler is preserved and trampoline chains back or calls original after exit.
- Add watchdog-safe timeout to return to menu if unresponsive.
- Test extensively in emulator if available, otherwise on device with full backups and rollback ready.

Deliverables
- `outputs/calculator_plan.md` (this file)
- Mapping artifacts linking UI primitives to addresses
- Trampoline/sector patches for calculator code and menu pointer update
- Restore and verification scripts

Notes & Risks
- Moderate to high complexity: requires deep RE to find drawing and input APIs.
- Flash write risks: always patch on a copy and verify readback before reboot.
