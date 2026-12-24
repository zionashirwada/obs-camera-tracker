import pathlib
import sys

import pefile

plugin, obs = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
folders = [plugin.parent, obs / "bin/64bit", pathlib.Path("C:/Windows/System32")]
missing = []
for library in pefile.PE(str(plugin)).DIRECTORY_ENTRY_IMPORT:
    name = library.dll.decode()
    if name.lower().startswith(("api-ms-win", "ext-ms-win")):
        continue
    found = next((folder / name for folder in folders if (folder / name).exists()), None)
    if not found:
        missing.append(f"{name} is not there")
        continue
    exported = {entry.name for entry in pefile.PE(str(found), max_symbol_exports=1 << 20).DIRECTORY_ENTRY_EXPORT.symbols}
    missing += [f"{name} has no {entry.name.decode()}" for entry in library.imports if entry.name and entry.name not in exported]
    print(f"{name}: {len(library.imports)} imports from {found}")
print("\n".join(missing) or "every import is there")
sys.exit(bool(missing))
