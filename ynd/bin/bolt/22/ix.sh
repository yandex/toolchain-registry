{% extends '//bin/clang/t/t/ix.sh' %}

{% block fetch %}
{% include '//ynd/lib/llvm/22/ver.sh' %}
{% endblock %}

{% block cmake_flags %}
{{super()}}
LLVM_TARGETS_TO_BUILD="X86;AArch64"
LLVM_ENABLE_PROJECTS="bolt"
BOLT_ENABLE_RUNTIME=ON
{% endblock %}

{% block llvm_targets %}
bolt
bolt_rt
{% endblock %}
