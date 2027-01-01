#!/bin/sh
# build_here.sh [output]: builds the room server on the machine it runs on with nothing but a C compiler and python3 (a Raspberry Pi, an
# Orange Pi, any Linux). The release's own builds use CMakeLists.txt.
set -e
cd "$(dirname "$0")"; O=${1:-cvs2_lobby}; G=${TMPDIR:-/tmp}/cvs2_gen_$$; mkdir -p "$G"; trap 'rm -rf "$G"' EXIT
python3 - "$G" <<'P'
import sys
for src, out, name in (("webui.html", "webui_html", "WEBUI_HTML"), ("chat_words.txt", "chat_words", "CHAT_WORDS"), ("lcdserverhub/install/lcd-hub-install.sh", "lcd_hub_install_sh", "LCD_HUB_INSTALL_SH")):
    b = open(src, "rb").read()
    open(f"{sys.argv[1]}/{out}.h", "w").write(f"static const unsigned char {name}[] = {{\n" + ",".join(map(str, b)) + f",0 }};\n#define {name}_LEN {len(b)}u\n")
P
${CC:-cc} -std=gnu11 -O2 -Wall -Wextra -Wno-format-truncation -D_GNU_SOURCE ${UPD_REPO:+-DUPD_REPO="\"$UPD_REPO\""} -I"$G" -Ilcdserverhub -o "$O" cvs2_lobby.c lcdserverhub/lcd_hub.c lcdserverhub/lcd_hub_main.c -lpthread -lm -ldl
ls -la "$O"
