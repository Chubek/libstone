# Save and restore

The bundled interpreter installs `save_restore.lua` once per session. A save
records local VM backing tables and a graphics stack frame. Restore copies the
saved contents back into those tables, so an existing alias, including an
interval made after the save, still refers to the same storage. A failed
`invalidrestore` check runs before rollback or file closure.

The interpreter test `postscript.save-restore` covers nested and skipped saves,
consumed save objects, dictionary access and capacity, cyclic and maximum-length
arrays, graphics state and graphics stack boundaries, and the operand,
dictionary, and execution stack checks. It also checks the surviving effects on
global VM, local string bytes and file positions, automatic closure of local
filters, local font name mappings and font validity, and restoration of
allocation, packing and object-format modes.

The session does not provide PostScript job encapsulation. Save and restore do
not roll back global VM or emitted pages. A restore targeting an outer graphics
stack from a callback with an isolated graphics stack fails with
`invalidrestore`.
