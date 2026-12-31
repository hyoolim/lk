# What the commands of this bundle share. TM_MADI is the madi program, if it isn't installed, and TM_MADI_LIBRARY the
# folder of the library that goes with it. Both are set in TextMate's settings under Variables
PATH=$PATH:/usr/local/bin:/opt/homebrew/bin

# Words for the shell, each in quotes
quote() {
    for word in "$@"; do
        printf "'%s' " "$(printf %s "$word" | sed "s/'/'\\\\''/g")"
    done
}

run_madi() {
    if [ -n "$TM_MADI_LIBRARY" ]; then
        "${TM_MADI:-madi}" -l "$TM_MADI_LIBRARY" "$@"
    else
        "${TM_MADI:-madi}" "$@"
    fi
}

has_madi() {
    command -v "${TM_MADI:-madi}" >/dev/null
}

need_madi() {
    if ! has_madi; then
        echo "Cannot find ${TM_MADI:-madi}. Install Madi, or set TM_MADI to where it is in the settings under Variables"
        exit 206 # Shows it in a tool tip
    fi
}

# For programs that are typed into
run_in_terminal() {
    line="cd $(quote "$TM_DIRECTORY")&& $(quote "${TM_MADI:-madi}")"
    [ -n "$TM_MADI_LIBRARY" ] && line="$line-l $(quote "$TM_MADI_LIBRARY")"
    osascript - "$line$(quote "$@")" >/dev/null <<'END'
on run argv
    tell application "Terminal"
        activate
        do script (item 1 of argv)
    end tell
end run
END
}

# Recordings of shop.madi are shop.gibo, shop-2.gibo and so on. Gives the newest
last_recording() {
    base=${TM_FILENAME%.madi}

    ls -t 2>/dev/null | while IFS= read -r name; do
        case $name in
        "$base".gibo | "$base"-*.gibo)
            number=${name#"$base"}
            number=${number%.gibo}
            number=${number#-}

            case $number in
            *[!0-9]*) ;;
            *) echo "$name" && break ;;
            esac
            ;;
        esac
    done
}
