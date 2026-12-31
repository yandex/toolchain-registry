{% extends '//ynd/zig/base.sh' %}

{% block version %}
0.16.0
{% endblock %}

{% block archive_hash %}
{% if linux and x86_64 %}
70e49664a74374b48b51e6f3fdfbf437f6395d42509050588bd49abe52ba3d00
{% elif linux and aarch64 %}
ea4b09bfb22ec6f6c6ceac57ab63efb6b46e17ab08d21f69f3a48b38e1534f17
{% elif darwin and arm64 %}
b23d70deaa879b5c2d486ed3316f7eaa53e84acf6fc9cc747de152450d401489
{% elif darwin and x86_64 %}
0387557ed1877bc6a2e1802c8391953baddba76081876301c522f52977b52ba7
{% else %}
{{ix.error('Unsupported Zig host')}}
{% endif %}
{% endblock %}
