{% extends '//ynd/bin/iwyu/24/ix.sh' %}

{% block postinstall %}
{{super()}}
# Check the finished package after the parent recipe creates the launcher.
# Regenerate the digest from the reviewed Linux package when updating these files.
cd "${out}"
for tool in include-what-you-use include-what-you-use.bin fix_includes.py iwyu_tool.py; do
    test -f "bin/$tool" && test -x "bin/$tool" || { echo "Missing executable: $tool" >&2; exit 1; }
done
python3 - <<'PY'
from hashlib import sha256
from pathlib import Path

files = [Path("bin") / name for name in ("include-what-you-use", "fix_includes.py", "iwyu_tool.py")]
for directory, pattern in (("lib/clang/20/include", "*"), ("share/include-what-you-use", "*.imp")):
    files.extend(path for path in Path(directory).rglob(pattern) if path.is_symlink() or not path.is_dir())

manifest = "".join(
    f"{sha256(path.read_bytes()).hexdigest()}  {path.as_posix()}\n"
    for path in sorted(files, key=Path.as_posix)
)
actual = sha256(manifest.encode("utf-8")).hexdigest()
if actual != "d34056e283eb569b12f2fd42a2b1a72a01aae18a9a78a7c7021969815bc6ac00":
    raise SystemExit(f"Unexpected IWYU shared files: {actual}")
PY
{% endblock %}
