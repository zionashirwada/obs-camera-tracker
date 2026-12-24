so="$1"; out="$2"
all=$(nm -u "$so" | sed 's/^ *_//' | grep -E "^(obs_|gs_|bfree|bmalloc|bzalloc|brealloc|bmemdup|blog|os_|vec[234]_|matrix4_|quat_|proc_handler|signal_handler|calldata|config_)" | sort -u)
{ echo "LIBRARY obs.dll"; echo EXPORTS; echo "$all" | grep -v '^obs_frontend_' | sed 's/^/	/'; } > "$out/obs.def"
{ echo "LIBRARY obs-frontend-api.dll"; echo EXPORTS; echo "$all" | grep '^obs_frontend_' | sed 's/^/	/'; } > "$out/obs-frontend-api.def"
wc -l "$out"/*.def
