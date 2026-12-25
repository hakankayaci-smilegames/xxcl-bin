# Load with gdb -x xbe-inspect/xxcl.gdb --args xbe-inspect/build/xbe-inspect ...
set pagination off
set breakpoint pending on
# The compatibility layer handles graphics register faults and thread suspension.
handle SIGSEGV nostop noprint pass
handle SIGUSR2 nostop noprint pass
break xbox_PsCreateSystemThreadEx
break xbox_HalReturnToFirmware
break xbe::unresolved_stub
define xxcl-threads
    info threads
    thread apply all bt 12
end
document xxcl-threads
Show native threads and their stacks.
end
define xxcl-pc
    info registers eip esp ebp eax ebx ecx edx esi edi
    x/8i $pc
end
document xxcl-pc
Show guest registers and instructions for the selected stopped thread.
end
echo Use run, xxcl-threads, xxcl-pc and continue. Use handle SIGSEGV stop print pass to inspect faults.\n
