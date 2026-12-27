# Hord starts bash with this file so that bash can mark where each prompt,
# command and output begins (OSC 133). It loads what a login shell would.
if [[ -r /etc/profile ]]; then . /etc/profile; fi
if [[ -r ~/.bash_profile ]]; then
  . ~/.bash_profile
elif [[ -r ~/.bash_login ]]; then
  . ~/.bash_login
elif [[ -r ~/.profile ]]; then
  . ~/.profile
fi

# Before 4.4, bash cannot say when a command starts.
if [[ $- == *i* && -z ${__hord_marks-} ]] && ((BASH_VERSINFO[0] > 4 || (BASH_VERSINFO[0] == 4 && BASH_VERSINFO[1] >= 4))); then
  __hord_marks=1

  __hord_before() {
    local status=$?
    builtin printf '\e]133;D;%s\a' "$status"
    return "$status"
  }

  # Runs last, because other hooks may set the prompt afresh each time.
  __hord_after() {
    if [[ $PS1 != *'133;A'* ]]; then PS1='\[\e]133;A;redraw=last\a\]'$PS1'\[\e]133;B\a\]'; fi
    if [[ $PS2 != *'133;A'* ]]; then PS2='\[\e]133;A;k=s\a\]'$PS2'\[\e]133;B\a\]'; fi
    if [[ ${PS0-} != *'133;C'* ]]; then PS0=${PS0-}'\e]133;C\a'; fi
  }

  if [[ -n ${BLE_VERSION-} ]]; then
    # ble.sh writes its own notes between the output and the next prompt.
    bleopt prompt_eol_mark=$'\e]133;D\a'"$bleopt_prompt_eol_mark"
    blehook POSTEXEC+=__hord_before
    blehook PRECMD+=__hord_after
    # It has drawn the first prompt already, and keeps PS1 to itself.
    if declare -F ble-edit/restore-PS1 ble-edit/adjust-PS1 >/dev/null; then
      ble-edit/restore-PS1
      __hord_after
      ble-edit/adjust-PS1
    fi
  elif ((BASH_VERSINFO[0] > 5 || (BASH_VERSINFO[0] == 5 && BASH_VERSINFO[1] >= 1))); then
    PROMPT_COMMAND=(__hord_before ${PROMPT_COMMAND[@]+"${PROMPT_COMMAND[@]}"} __hord_after)
  else
    PROMPT_COMMAND=__hord_before$'\n'${PROMPT_COMMAND-}$'\n'__hord_after
  fi
fi
