{% extends '//ynd/zig/base.sh' %}

{% block version %}
0.17.0
{% endblock %}

{% block archive_hash %}
{% if linux and x86_64 %}
1cbe9df9f27e6b78d14ccbca43b6703a404ef79ef1c463de901d7f088d4e2026
{% elif linux and aarch64 %}
9e8d11661d4ae3bd57702a3832781e23ad151dde5798e16a5ccd503f65234ff8
{% elif darwin and arm64 %}
b607e9b9234790a008116ae5bdb71c6243b84b9fb42a53a9e70fde41c06c536a
{% elif darwin and x86_64 %}
4f9a1c5269aa17ebda5e6d3c2b89d6cbf36f7d2b22a0306e9ab98f25f95529c6
{% else %}
{{ix.error('Unsupported Zig host')}}
{% endif %}
{% endblock %}
