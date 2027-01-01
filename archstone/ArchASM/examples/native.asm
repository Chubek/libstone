{# QMR preprocessing happens first. #}
.text
.global exchange
.type exchange, @function
exchange:
{% for i=1,data.count do %}
    mov rax, rbx
{% end %}
    not rax
.size exchange, .-exchange
.struct Record, tag:u32, bytes:u8[4], value:u64
.data
.instance Record, record
.global address
address:
    .quad exchange
