; program-info: plain
        .export _table
        .import _outer, _leaf, _leaf
        .rodata
_table: .addr _outer, _leaf, _leaf
