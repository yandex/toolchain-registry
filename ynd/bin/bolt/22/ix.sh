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

{% block patch %}
{{super()}}
(base64 -d | patch -p1) << EOF
{{ix.load_file('patches/runtime-pic.patch') | b64e}}
EOF
{% endblock %}

{% block postinstall %}
# BOLT links these archives at runtime. IX removes lib/ from bin packages.
runtime_dir="${tmp}/bolt-runtime"
mkdir -p "${runtime_dir}"
mv "${out}/lib/libbolt_rt_hugify.a" "${out}/lib/libbolt_rt_instr.a" "${runtime_dir}/"
{{super()}}
mkdir -p "${out}/lib"
mv "${runtime_dir}/libbolt_rt_hugify.a" "${runtime_dir}/libbolt_rt_instr.a" "${out}/lib/"
{% endblock %}
