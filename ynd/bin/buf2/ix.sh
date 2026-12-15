{% extends '//die/go/build.sh' %}

{% block pkg_name %}
buf
{% endblock %}

{% block version %}
1.54.0
{% endblock %}

{% block go_url %}
https://github.com/bufbuild/buf/archive/refs/tags/v{{self.version().strip()}}.tar.gz
{% endblock %}

{#
    Attention: go_sha is NOT the sha256 of the tarball fetched from go_url.
    die/go/vendor.sh downloads the sources, runs `go mod vendor` and packs the
    result into a deterministic .tar.lz4; go_sha is the sha256 of that archive.
    The only way to obtain it is to read it from the first (failing) build log.
    See https://st.yandex-team.ru/DEVTOOLSSUPPORT-69816 for the details.
#}
{% block go_sha %}
db8cc9c55c0b2bac433861bb58e657200627d687265115bcebc09462a19673d1
{% endblock %}

{% block go_bins %}
{% if mingw32 %}
buf.exe
{% else %}
buf
{% endif %}
{% endblock %}

{% block build %}
{% if mingw32 %}
GOOS=windows
{% endif %}
{{super()}}
{% endblock %}

{% block go_build_flags %}
{% if mingw32 %}
-o buf.exe ./cmd/buf
{% else %}
-o buf ./cmd/buf
{% endif %}
{% endblock %}

{% block go_tool %}
bin/go/lang/23
{% endblock %}

{% block install %}
mkdir -p ${out}/bin
cp {{self.go_bins().strip()}} ${out}/bin
{% endblock %}
