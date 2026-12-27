# Marks where each prompt, command and output begins (OSC 133). From version 4,
# fish does this itself, except where typing begins.
functions --copy fish_prompt __hord_left
function fish_prompt
    __hord_left
    printf '\e]133;B\a'
end
if functions --query fish_right_prompt
    functions --copy fish_right_prompt __hord_right
    function fish_right_prompt
        printf '\e]133;P;k=r\a'
        __hord_right
        printf '\e]133;B\a'
    end
end
if string match -qr '^[0-3]\.' -- $version
    function __hord_prompt --on-event fish_prompt
        printf '\e]133;A\a'
    end
    function __hord_preexec --on-event fish_preexec
        printf '\e]133;C\a'
    end
    function __hord_postexec --on-event fish_postexec
        printf '\e]133;D;%s\a' $status
    end
end
