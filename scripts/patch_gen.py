"""Copy one region's generated code into src/gen/<region> and put the port's hooks in.

    py -3.12 scripts/patch_gen.py usa [japan europe korea]

Addresses come from config/addresses.json, found by byte signature, so one set of hooks serves every region. Every
anchor must match exactly once: a silently unpatched build looks like a regression.
Only files whose text changes are rewritten, so a rebuild compiles just those.
"""
import json, os, re, struct, sys, glob
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ADDR = json.load(open(os.path.join(ROOT, "config", "addresses.json")))

def sub1(c, rx, rep, what):
    n = len(re.findall(rx, c))
    if n != 1:
        raise SystemExit("FATAL: anchor '%s' matched %d times, expected 1" % (what, n))
    return re.sub(rx, rep, c)

def tourney(body):
    """Online the select screen asks only what a tournament does (src/cvs2_netplay.c, cvs2_tourney_page). The updated USA program's places."""
    def top(va, page): body(va, lambda b: sub1(b, r"(loc_%08X: ;\n)" % va, lambda m: m.group(1) + "    { extern int cvs2_tourney_page(uint32_t, int); if (cvs2_tourney_page(MEM32(esp + 4), %d)) { esp += 4; return; } }\n" % page, "select page %X" % va))
    top(0x08C730, 0); top(0x089C20, 1)               # the handicap; EO-ISM or AC-ISM
    body(0x08C310, lambda b: sub1(b, r"(loc_0008C3E2: ;\n)", lambda m: m.group(1) + "    { extern int cvs2_tourney_stage(void); if (cvs2_tourney_stage()) { MEM8(0x5EE1B0) = 0xB; eax = 0x10; } }\n", "stage page"))

def rules(body):
    """The Dreamcast's fight rules (src/cvs2_rules.c, docs/RULES.md): at each place where EO changed the fight, the old way when cvs2_dc_rules() says
    so. The places are the updated USA program's (0x102); each must match as often as it is written here."""
    Q = "{ extern int cvs2_dc_rules(void); if (%scvs2_dc_rules()) %s }"
    def line(va, text, new, times=1):                # a line of the routine replaced; %s: the line itself
        def f(b):
            n = b.count("    " + text + "\n")
            if n != times: raise SystemExit("FATAL: rules: sub_%08X has %d of '%s', expected %d" % (va, n, text, times))
            return b.replace("    " + text + "\n", "    " + new.replace("%s", text) + "\n")
        body(va, f)
    def at(va, loc, new): line_ = "loc_%08X: ;\n" % loc; body(va, lambda b: sub1(b, "(%s)" % re.escape(line_), lambda m: m.group(1) + "    " + new + "\n", "rules %08X" % loc))
    eo_only = lambda va, text, times=1: line(va, text, Q % ("!", "%s"), times)
    # roll cancels: a special move or a super does not end the roll's 27 frames without being hit
    eo_only(0x132DB0, "MEM8(esi + 0x14F) = LO8(eax);"); eo_only(0x132E60, "MEM8(esi + 0x14F) = LO8(eax);")
    # damage by character: Sagat, Blanka, Cammy 95 %, Kyosuke, Zangief, Maki, Eagle, Vice 105 %
    at(0x060EA0, 0x61106, Q % ("", "{ POP32(esp, esi); POP32(esp, ebp); goto loc_00061238; }"))
    # P groove: no super out of a special move
    at(0x132280, 0x132646, Q % ("", "if (MEM8(eax + 0x1D7) == 2) MEM8(eax + 0x1F0) = 0;"))
    # a parry stops the attacker for 17 frames, not 20
    line(0x062810, "MEM8(eax + 0x14E) = 0x14;", "%s " + Q % ("", "MEM8(eax + 0x14E) = 0x11;"))
    # A groove: no custom combo out of an attack in the air
    at(0x1523C0, 0x1523ED, Q % ("", "{ SET_LO8(edx, 3); goto loc_00152402; }"))
    # a super may still come out of a move once the opponent is beaten
    line(0x1533D0, "SET_LO8(edx, MEM8(esi + 0x1F7));", "%s " + Q % ("", "SET_LO8(edx, 0);"), 2)
    for va in (0x153120, 0x153270): line(va, "SET_LO8(ebx, MEM8(esi + 0x1F7));", "%s " + Q % ("", "SET_LO8(ebx, 0);"), 2)
    # Cammy comes down from her Cannon Spike's bounce faster
    line(0x0DBCE0, "MEM32(eax + 0x9C) = 0xFFFF9800u;", "%s " + Q % ("", "MEM32(eax + 0x9C) = 0xFFFF8000u;"))
    # Kyosuke can be hit during his super's throw
    eo_only(0x1115A0, "MEM8(esi + 0x140) = 1;"); eo_only(0x1118F0, "MEM8(esi + 0x140) = 0;")
    # Hibiki's super leaves a raging K groove its last life, and her gauge alone
    at(0x11B900, 0x11B940, Q % ("", "goto loc_0011B947;"))
    at(0x11B900, 0x11B964, Q % ("", "{ MEM8(esi + 4) = 1; MEM8(esi + 5) = 4; MEM8(esi + 6) = 2; MEM8(esi + 7) = 5; MEM16(esi + 0x1C) = 0x78; goto loc_0011B9DA; }"))
    # what a move leaves set: Chun-Li's near heavy kick, Akuma's landing, Kim's flying kicks, Maki as she is reset
    eo_only(0x0C61A0, "MEM8(esi + 0x159) = LO8(ecx);"); eo_only(0x0DF780, "MEM8(esi + 0x157) = 0;")
    eo_only(0x0EEE50, "MEM8(esi + 0x1F4) = LO8(eax);"); eo_only(0x1320C0, "MEM8(esi + 0x3E4) = LO8(ebx);")

def run(region):
    A = {k: int(v, 16) for k, v in ADDR[region].items()}
    src = os.path.join(ROOT, "work", region, "gen"); dst = os.path.join(ROOT, "src", "gen", region)
    files = {os.path.basename(p): open(p, encoding="utf-8", newline="").read().replace("\r\n", "\n")
             for p in glob.glob(os.path.join(src, "*"))}
    if not files: raise SystemExit("FATAL: no generated code in " + src)
    where = {}
    for n, c in files.items():
        if n.endswith(".c"):
            for m in re.finditer(r"^void sub_([0-9A-F]{8})\(void\)\n\{", c, re.M): where[int(m.group(1), 16)] = n

    def body(va, fn):
        name = where.get(va)
        if name is None: raise SystemExit("FATAL: %s: sub_%08X not generated" % (region, va))
        c = files[name]; i = c.index("void sub_%08X(void)\n{" % va); j = c.index("\n}\n", i) + 3
        files[name] = c[:i] + fn(c[i:j]) + c[j:]
    def after_loc(va, off, code, what):
        body(va, lambda b: sub1(b, r"(loc_%08X: ;\n)" % (va + off), lambda m: m.group(1) + "    " + code + "\n", what))
    def wrap(va, pre, post):
        def f(b):
            n = "sub_%08X" % va
            return (b.replace("void %s(void)" % n, "static void %s_orig(void)" % n, 1) +
                    "/* cvs2: the music library's lock */\nvoid %s(void)\n{\n    extern void cvs2_adx_lock(void), cvs2_adx_unlock(void);\n"
                    "    (void)cvs2_adx_lock; (void)cvs2_adx_unlock;\n    %s%s_orig();%s\n}\n" % (n, pre, n, post))
        body(va, f)

    k = A["KickOff"]
    after_loc(k, 0x00, "{ extern int recomp_kick_fast(void); if (recomp_kick_fast()) return; }", "kick hint")
    after_loc(k, 0x40, "{ extern void cvs2_kick_flush_wait(uint32_t); cvs2_kick_flush_wait(eax); }", "flush wait")
    # The same wait stands alone (BlockOnFence calls it) and in one or two more kicks: a bare loop there held the game
    # thread's core at full speed until the pushbuffer thread came round.
    name, rx = where[k], r"(loc_[0-9A-F]{8}: ;\n)(    _fa = \(uint32_t\)\(MEM32\(eax \+ 0x100410\)\) & 0xFFFFFFFFu; _fb = \(uint32_t\)\(0x10000\))"
    files[name], n = re.subn(rx, lambda m: m.group(1) + "    { extern void cvs2_kick_flush_wait(uint32_t); cvs2_kick_flush_wait(eax); }\n" + m.group(2), files[name])
    left = sum(len(re.findall(rx, c)) for f, c in files.items() if f.endswith(".c"))
    if n not in (2, 3) or left: raise SystemExit("FATAL: %s: %d more flush waits patched, %d left" % (region, n, left))
    body(k, lambda b: sub1(b, r"(loc_%08X: ;\n(?:[^\n]*\n){4}    MEM32\(eax \+ 0x40\) = edx;\n)" % (k + 0x4C),
         lambda m: m.group(1) + "    { extern void cvs2_kick_put(uint32_t, uint32_t); cvs2_kick_put(eax, edx); }\n", "kick put"))
    if region == "usa": rules(body); tourney(body)
    after_loc(A["BlockOnFence"], 0xF0, "{ extern void cvs2_fence_wait(uint32_t, uint32_t); cvs2_fence_wait(esi, edi); }", "fence wait")
    body(A["VblankISR"], lambda b: sub1(b, r"(    MEM32\(edi \+ 0x600100\) = ecx;\n)",
         lambda m: m.group(1) + "    { extern int xbox_VblankAckNow(void); xbox_VblankAckNow(); } /* cvs2: the ack takes effect at once */\n", "vblank ack"))
    body(A["DsoundISR"], lambda b: sub1(b, r"(    ecx = MEM32\(ecx \+ eax \* 4 \+ 0x2C0\);\n)",
         lambda m: m.group(1) + "    if (!ecx) { extern void cvs2_voice_gone(uint32_t); cvs2_voice_gone(eax); esp += 8; return; } /* cvs2: the sound is gone */\n", "voice gone"))
    x = A["XpCancelRequest"]
    after_loc(x, 0x28, "{ extern int cvs2_p0_off(void); extern void cvs2_cancel_completed(uint32_t); if ((MEM8(esi + 0x22) & 8) && !cvs2_p0_off()) "
              "{ cvs2_cancel_completed(esi); goto loc_%08X; } } /* cvs2: already completed */" % (x + 0xA2), "cancel completed")
    L, U = "cvs2_adx_lock(); ", " cvs2_adx_unlock();"
    wrap(A["adx_tick"], L, U)
    for a in ("adx_lockcb", "adx_count_lock"): wrap(A[a], L, "")
    for a in ("adx_unlockcb", "adx_count_unlock"): wrap(A[a], "", U)

    def bot(b):                                      # the game's input routine: the bot's keys go in here (src/cvs2_bot.c)
        n = "sub_%08X" % A["pl_lever_set"]
        return (b.replace("void %s(void)" % n, "static void %s_orig(void)" % n, 1) + "/* cvs2: the bot */\nvoid %s(void)\n{\n"
                "    extern void cvs2_bot_pre(uint32_t), cvs2_bot_post(void);\n    cvs2_bot_pre(MEM32(esp + 4));\n    %s_orig();\n    cvs2_bot_post();\n}\n" % (n, n))
    body(A["pl_lever_set"], bot)

    def setvol(b):                                   # the music's volume (src/cvs2_settings.c)
        n = "sub_%08X" % A["setvol"]
        return (b.replace("void %s(void)" % n, "static void %s_orig(void)" % n, 1) + "/* cvs2: the player's music level */\nvoid %s(void)\n{\n"
                "    extern void cvs2_music_setvol(void (*)(void));\n    cvs2_music_setvol(%s_orig);\n}\n" % (n, n))
    body(A["setvol"], setvol)

    def pictures(b):                                 # the game's pixel-by-pixel picture copy (src/cvs2_pictures.c)
        n = "sub_%08X" % A["picture_copy"]
        return (b.replace("void %s(void)" % n, "static void %s_orig(void)" % n, 1) + "/* cvs2: native */\nvoid %s(void)\n{\n"
                "    extern int cvs2_copy_picture(uint32_t, uint32_t, void (*)(void));\n"
                "    int r = cvs2_copy_picture(MEM32(esp + 4), MEM32(esp + 8), %s_orig);\n"
                "    if (!r) %s_orig(); else if (r == 1) { eax = 1; esp += 4; }\n}\n" % (n, n, n))
    body(A["picture_copy"], pictures)

    for name, kind in (("settings_init", 0), ("settings_load", 0), ("settings_save", 1), ("judge_win", 2), ("judge_extra", 2)):   # src/cvs2_unlock.c
        n = "sub_%08X" % A[name]
        body(A[name], lambda b: b.replace("void %s(void)" % n, "static void %s_orig(void)" % n, 1) + "/* cvs2: unlock all */\nvoid %s(void)\n{\n"
             "    extern void cvs2_unlock_wrap(int, void (*)(void));\n    cvs2_unlock_wrap(%d, %s_orig);\n}\n" % (n, kind, n))

    w = A["BlockUntilVBlank"]                         # the wait at the end of a frame (src/cvs2_frame.c)
    body(A["frame_end"], lambda b: sub1(b, r"RECOMP_ABI_CALL\(0x%08Xu, sub_%08X\);" % (w, w),
         "{ extern int cvs2_frame_wait(void (*)(void)); if (cvs2_frame_wait(sub_%08X)) esp += 4; }" % w, "frame wait"))

    if "frame_top" in A:                             # netplay (src/cvs2_netplay.c): USA only so far
        def frame(b):
            n = "sub_%08X" % A["frame_top"]
            return (b.replace("void %s(void)" % n, "static void %s_orig(void)" % n, 1) + "/* cvs2: one frame, or a rollback's several */\nvoid %s(void)\n{\n"
                    "    extern void cvs2_net_frame(void (*)(void));\n    cvs2_net_frame(%s_orig);\n}\n" % (n, n))
        body(A["frame_top"], frame)
        for a in ("fx_state", "fx_draw1", "fx_draw2", "fx_models", "fx_load", "fx_sound1", "fx_sound2", "fx_sound3", "fx_volume", "fx_present"):   # not in a frame that is run again
            after_loc(A[a], 0, "{ extern int cvs2_net_fast(void); if (cvs2_net_fast()) { esp += 4; return; } }", a)
        # online the loader's step 0 ends its frame. Else it asks at once whether the music has stopped, and a slow PC gets another answer
        if region == "usa": after_loc(A["fx_load"], 0x3C, "{ extern int cvs2_net_steady(void); if (cvs2_net_steady()) { MEM32(0x3389D0) = 0; MEM8(0x5DD424) = 1; POP32(esp, ebx); POP32(esp, esi); esp += 4; return; } }", "loader step 0")
        for a in ("net_tex_new", "net_tex_free", "net_load", "net_wait_loop"):     # a frame that does this cannot be run again
            after_loc(A[a], 0, "{ extern void cvs2_net_unsafe(uint32_t); cvs2_net_unsafe(0x%XU); }" % A[a], a)
        after_loc(A["fx_rumble"], 0, "{ extern int cvs2_net_rumble(uint32_t); if (!cvs2_net_rumble(esp + 4)) { esp += 4; return; } }", "rumble")
        after_loc(A["net_local_time"], 0, "{ extern int cvs2_net_clock(uint32_t); if (cvs2_net_clock(MEM32(esp + 4))) { esp += 8; return; } }", "GetLocalTime")
        after_loc(A["net_sound"], 0, "{ extern int cvs2_net_sound(uint32_t); if (!cvs2_net_sound(MEM32(esp + 4))) { eax = 0; esp += 4; return; } }", "sound queue")
        def pads(b):
            n = "sub_%08X" % A["pad_fill"]
            return (b.replace("void %s(void)" % n, "static void %s_orig(void)" % n, 1) + "/* cvs2: the pads of a replay */\nvoid %s(void)\n{\n"
                    "    extern void cvs2_net_pads(void); extern int cvs2_net_pads_again(void);\n    if (cvs2_net_pads_again()) { esp += 4; return; }\n    %s_orig();\n    cvs2_net_pads();\n}\n" % (n, n))
        body(A["pad_fill"], pads)
        body(A["reset_check"], lambda b: sub1(b, r"PUSH32\(esp, 0xFFFFFFFFu\);(\n    PUSH32\(esp, 0x%08Xu\); RECOMP_ABI_CALL\(0x%08Xu)" % (A["reset_check"] + 0x61, A["soft_reset"]),
             r"PUSH32(esp, 1); /* cvs2: to the title; -1 starts the console again, which ended this program */\1", "soft reset"))
        for name in ("main", "start", "end", "stop", "begin", "status"):       # matches kept and played back (src/cvs2_replay.c)
            n = "sub_%08X" % A["replay_" + name]
            body(A["replay_" + name], lambda b: b.replace("void %s(void)" % n, "static void %s_orig(void)" % n, 1) + "/* cvs2: replays */\nvoid %s(void)\n{\n"
                 "    extern void cvs2_replay_%s(void (*)(void));\n    cvs2_replay_%s(%s_orig);\n}\n" % (n, name, name, n))

    # The library's memcpy and memmove (the same code, twice). Their jump tables end up in pieces when a function is thought to begin inside
    # them, and a piece does not know the others' targets: a short copy then never came back (Insignia's sign-in, 2026-12-30). Whole here.
    d = open(os.path.join(ROOT, "discs", "usatu" if region == "usa" else region, "default.xbe"), "rb").read(); u = lambda o: struct.unpack_from("<I", d, o)[0]
    secs = [struct.unpack_from("<4I", d, u(0x120) - u(0x104) + i * 56 + 4) for i in range(u(0x11C))]
    head, o, n_copy = bytes.fromhex("558bec57568b750c8b4d108b7d088bc18bd103c63bfe76083bf8"), -1, 0
    while (o := d.find(head, o + 1)) >= 0:
        a = next(v + o - r for v, _, r, rs in secs if r <= o < r + rs); n = "sub_%08X" % a; n_copy += 1
        body(a, lambda b: b.replace("void %s(void)" % n, "static void %s_orig(void)" % n, 1) + "/* cvs2: a copy in one piece; registers or the like (MMIO) as the game does it */\nvoid %s(void)\n{\n"
             "    uint32_t to = MEM32(esp + 4), from = MEM32(esp + 8), n = MEM32(esp + 12);\n"
             "    if ((uint64_t)to + n > 0xFD000000u || (uint64_t)from + n > 0xFD000000u) { %s_orig(); return; }\n"
             "    memmove((void *)XBOX_PTR(to), (const void *)XBOX_PTR(from), n); eax = to; ecx = edx = 0; esp += 4;\n}\n" % (n, n))
    if n_copy != 2: raise SystemExit("FATAL: %s: memcpy found %d times" % (region, n_copy))
    if "save_sign" in A:                             # saves are signed with the same key whoever's console it is (src/cvs2_live.c)
        after_loc(A["save_sign"], 0x64, "{ extern uint32_t cvs2_save_key(uint32_t); eax = cvs2_save_key(eax); }", "save key")
    if "xnet_split" in A:                            # XNet's key exchange: the lifter cut it between "test eax, eax" and this je, so it was never taken
        after_loc(A["xnet_split"], 0, "if (eax == 0) goto loc_%08X;" % (int(str(A["xnet_split"]), 0) + 0x47), "xnet split")
    if "launch_dash" in A:                           # the Xbox dashboard (create an account, network trouble): there is none here (src/cvs2_live.c)
        after_loc(A["launch_dash"], 0, "{ extern int cvs2_live_dashboard(uint32_t); if (cvs2_live_dashboard(esp)) { eax = 0x80004005u; esp += 20; return; } }", "dashboard")
        # the sign-in box: back to its list, as its own "No" does, before it stops the sound for the launch
        after_loc(A["signin_dash"], 0x3C, "{ extern int cvs2_live_dash_box(uint32_t); if (cvs2_live_dash_box(MEM32(esi + 0x1CC))) { MEM32(esi + 4) = 1; MEM32(esi + 8) = 0; goto loc_%08X; } }"
                  % (A["signin_dash"] + 0x7E), "dashboard box")

    # Jump tables decoded as code can hold `mov esp, cr1` (Europe 0xC2150), which is not C. Never reached; says so if it is.
    for f in list(files):
        if f.endswith(".c"):
            files[f] = re.sub(r"(?m)^    (\w+ = [cd]r\d);$", r'    RECOMP_UNIMPL("\1", 0u);', files[f])

    # Bring-up only: CVS2_PROBES=17CCF0,17CBF0 reports each call of those functions (src/cvs2_probe.c).
    for t in filter(None, os.environ.get("CVS2_PROBES", "").split(",")):
        v = int(t, 16)
        body(v, lambda b: b.replace("loc_%08X: ;\n" % v, "loc_%08X: ;\n    { extern void cvs2_probe(uint32_t); cvs2_probe(0x%Xu); }\n" % (v, v), 1))

    # Sound chip registers named by a constant address (0xFE800000-0xFE87FFFF): call the APU instead of faulting into it.
    num = r"(-\d{8,10}|0x[0-9A-Fa-f]{8}u?)"
    val = lambda s: (int(s) & 0xFFFFFFFF) if s[0] == "-" else int(s.rstrip("u"), 16)
    apu = lambda s: 0xFE800000 <= val(s) < 0xFE880000
    count = [0]
    def wr(m):
        if not apu(m.group(1)): return m.group(0)
        count[0] += 1
        return "    { extern void xbox_ApuWrite32(uint32_t, uint32_t); xbox_ApuWrite32(0x%08Xu, %s); }" % (val(m.group(1)), m.group(2))
    def rd(m):
        if not apu(m.group(2)): return m.group(0)
        count[0] += 1
        return "    { extern uint32_t xbox_ApuRead32(uint32_t); %s = xbox_ApuRead32(0x%08Xu); }" % (m.group(1), val(m.group(2)))
    for n in list(files):
        if n.endswith(".c"):
            files[n] = re.sub(r"(?m)^    (\w+) = MEM32\(%s\);" % num, rd, re.sub(r"(?m)^    MEM32\(%s\) = ([^;\n]+);" % num, wr, files[n]))

    # the region's addresses for the hand-written code
    d = open(os.path.join(ROOT, "discs", "usatu" if region == "usa" else region, "default.xbe"), "rb").read()
    u32 = lambda o: struct.unpack_from("<I", d, o)[0]
    base = u32(0x104); secs = [struct.unpack_from("<5I", d, u32(0x120) - base + i * 56) for i in range(u32(0x11C))]
    def at(va):
        for f, v, vs, r, rs in secs:
            if v <= va < v + rs: return r + va - v
    entry = u32(0x128) ^ 0xA8FC57AB
    dev = u32(at(k + 0x1B) + 1); idle = A["adx_idle_thread"]; flag = u32(at(idle) + 1)
    assert d[at(k + 0x1B)] == 0xA1 and d[at(idle)] == 0xA1 and entry == A["mainCRT"]
    files["cvs2_region.h"] = ("/* written by scripts/patch_gen.py for region '%s' */\n#define CVS2_REGION_NAME \"%s\"\n#define CVS2_ENTRY_POINT 0x%08Xu\n"
        "#define CVS2_D3D_DEVICE 0x%08Xu\n#define CVS2_VA_IDLE 0x%08Xu\n#define CVS2_FN_IDLE sub_%08X\n#define CVS2_IDLE_FLAG 0x%08Xu\n"
        % (region, region, entry, dev, idle, idle, flag))
    files["cvs2_region.h"] += "#define CVS2_SAVED 0x%08Xu\n#define CVS2_CHARS 0x%08Xu\n#define CVS2_STATE 0x%08Xu\n" % (A["data_saved"], A["data_chars"], A["data_state"])
    if "frame_top" in A: files["cvs2_region.h"] += ("#define CVS2_NET_HOOKS 1\n#define CVS2_FN_GAME_ENTRANCE sub_%08X\n#define CVS2_FN_SOFT_RESET sub_%08X\n#define CVS2_FN_NET_SOUND sub_%08X\n"
        "extern void CVS2_FN_GAME_ENTRANCE(void), CVS2_FN_SOFT_RESET(void), CVS2_FN_NET_SOUND(void);\n" % (A["game_entrance"], A["soft_reset"], A["net_sound"]))
    if region == "usa":                              # what makes the updated program from the disc's (src/cvs2_update.h)
        sys.path.insert(0, os.path.join(ROOT, "scripts")); import make_update
        files["cvs2_region.h"] += "#define CVS2_HAS_UPDATE 1\n"
        files["cvs2_region.h"] += "#define CVS2_DC_RULES 1\n#define CVS2_T_LIFE 0x002B6360u\n#define CVS2_T_CHARGE 0x002B6540u\n"
        files["cvs2_update.inc"] = make_update.data(open(os.path.join(ROOT, "discs", "usa", "default.xbe"), "rb").read(), d)
    os.makedirs(dst, exist_ok=True); wrote = 0
    for n in set(os.listdir(dst)) - set(files): os.remove(os.path.join(dst, n))
    for n, c in files.items():
        p = os.path.join(dst, n)
        if not os.path.exists(p) or open(p, encoding="utf-8", newline="").read() != c:
            open(p, "w", encoding="utf-8", newline="").write(c); wrote += 1
    print("%s: %d files, %d written, %d sound chip accesses direct, device 0x%08X" % (region, len(files), wrote, count[0], dev))

for r in sys.argv[1:] or ["usa"]: run(r)
