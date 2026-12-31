{% extends '//die/std/ix.sh' %}

{% block fetch %}
https://ziglang.org/download/{{self.version().strip()}}/zig-{{'aarch64' if aarch64 or arm64 else 'x86_64'}}-{{'macos' if darwin else 'linux'}}-{{self.version().strip()}}.tar.xz
sha:{{self.archive_hash().strip()}}
{% endblock %}

{% block install %}
mv zig lib LICENSE ${out}/
{% endblock %}

{% block postinstall %}
# Zig loads the standard library and target headers relative to its executable.
test -x ${out}/zig
test -s ${out}/lib/std/std.zig
test -s ${out}/lib/compiler_rt.zig
{% endblock %}
