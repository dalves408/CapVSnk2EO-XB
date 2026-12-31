"""recomplauncher.json for RecompLauncher (https://recomplauncher.com/sdk): prints the Windows ZIP's; --linux: the AppImage's, which
port/linux/build_appimage.sh packs. scripts/package.sh puts the other in the ZIP. After MvC2's (mvc2_pc/scripts/recomplauncher_manifest.py)."""
import json, sys
# Redump, Microsoft Xbox, Capcom vs. SNK 2 EO, USA, CC-008 (redump.org/disc/43494): the image this port was made from, compared 2026-12-30.
DUMPS = [{'name': 'Capcom vs. SNK 2 EO (USA)', 'size': 7825162240, 'crc32': '458396e4'}]
BORDERS = ['Blaze', 'Blue Flame', 'Embers', 'Rings of Light', 'Rivals', 'Steel']

def manifest(linux):
    D = '{data}'; home = D if linux else '{install}'      # beside an AppImage's program is replaced by updates
    def row(i, label, key, choices, default, help_=None):
        r = {'id': i, 'label': label, 'choices': [{'label': n, 'set': {key: str(v)}} for n, v in choices], 'defaults': {key: str(default)}}
        if help_: r['help'] = help_
        return r
    T = [('Off', 0), ('On', 1)]; L = [('Off', 0), ('Low', 1), ('High', 2)]
    S = [row('scale', 'Render scale', 'display/resolution_scale', [('Original', 1), ('Medium', 2), ('High', 3)] + ([('Screen', 4)] if linux else []), 1,
             'Original is the game as it was. Medium and High draw it sharper and need a faster graphics card.'),
         row('upscaling', 'Upscaling', 'display/upscaling', T, 0, 'Sharper when the picture is shown larger than it is drawn.'),
         row('sprite-filter', 'Sprite filter', 'display/sprite_filter', [('Off', 0), ('xBR', 1), ('OmniScale', 2), ('ScaleFX', 3)], 0,
             'Smooths the characters only. Works best at render scale Medium or High.'),
         row('sprite-smoothing', 'Sprite smoothing', 'display/sprite_smoothing', L, 0),
         row('sprite-sharpen', 'Sprite sharpen', 'display/sprite_sharpen', L, 0),
         row('hires-textures', 'Hi-res textures', 'display/hires_textures', T, 1,
             'Sharper menus, portraits, stages and effects. The game downloads them (442 MB): ' + ('by itself after the first start.' if linux else 'F1 > VIDEO > Hi-res textures.')),
         row('fullscreen', 'Fullscreen', 'display/fullscreen', T, 1 if linux else 0, 'Big Picture mode always starts fullscreen.')]
    if not linux:
        S.append(row('window-size', 'Window size', 'display/window_scale', [('640x480', 1), ('1280x960', 2), ('1920x1440', 3), ('2560x1920', 4)], 2,
                     'A size too large for your screen is reduced to fit.'))
    S += [row('stretch', 'Stretch image', 'display/stretch', [('Off (4:3)', 0), ('On (fills window)', 1)], 0),
          row('border', 'Border', 'display/border', [('None', 'none')] + [(b, b + '.png') for b in BORDERS], 'Blaze.png',
              "The picture beside the 4:3 game on a wide screen. Your own from the borders folder can be chosen in the game's F1 menu."),
          row('vsync', 'VSync', 'display/vsync', T, 1),
          row('rumble-strong', 'Strong rumble', 'input/rumble_strong', T, 1),
          row('fight-rules', 'Fight rules', 'game/eo_rules', [('Dreamcast', 0), ('Xbox EO', 1)], 0,
              'Dreamcast is the version tournaments use. Both players of a direct match need the same; in a room the server decides. Xbox Live always plays by Xbox EO.'),
          row('replays', 'Save every match', 'replay/save', T, 1, 'VS Mode matches are kept and can be watched again from the F1 menu.')]
    prog = 'CvS2-Recomp-x86_64.AppImage' if linux else 'cvs2_recomp.exe'
    return {
        '$schema': 'https://recomplauncher.com/schema/recomplauncher.json', 'format': 1, 'name': 'Capcom vs. SNK 2 EO', 'repo': 'dalves408/CapVSnk2EO-XB',
        'inputs': [{'id': 'game', 'label': 'Your Capcom vs. SNK 2 EO Xbox disc image (.iso, USA) or the folder with its files (the one that holds default.xbe).',
                    'help': 'Only the USA version works.', 'formats': [{'type': 'file', 'extensions': ['iso', 'xiso']}, {'type': 'folder'}],
                    'check': {'file': 'default.xbe', 'xdvdfs': 'default.xbe'}, 'dumps': DUMPS}],
        'start': {'program': [prog], 'opens': 'game'},
        'prepare': {'program': [prog if linux else 'cvs2_import.exe'], 'args': ['--prepare', '--game={input:game}', f'--out={home}/game_files'],
                    'label': 'Game files from your disc', 'done': [f'{home}/game_files/default.xbe'], 'keeps_copy': True},     # a new release finds them complete
        'system': {**({'linux': {'glibc': '2.35', 'graphics': {'vulkan': '1.0'}}} if linux else {'windows': {'version': '10', 'graphics': {'d3d11': '11_0'}}}),
                   'minimum': {'os': '64-bit Linux from 2022 or later (SteamOS 3, Ubuntu 22.04)' if linux else 'Windows 10 or 11, 64-bit',
                               'gpu': 'A graphics card with a Vulkan driver' if linux else 'A graphics card with Direct3D 11', 'storage': '450 MB, and 1.3 GB for the hi-res textures'}},
        'config': [{'format': 'ini', 'file': [{'path': D + '/settings.ini'}], 'new': {k: v for r in S for k, v in r['defaults'].items()}}], 'settings': S,
        'saves': [D + '/SaveData'], 'android_saves_shared': True,                 # the app's side is its save door (AndroidManifest.xml)
        'folders': {'saves': [{'path': D + '/SaveData'}], 'data': [{'path': D}], 'game': [{'path': home + '/game_files'}], 'replays': [{'path': D + '/replays'}],
                    'textures': [{'path': D + '/texture_pack'}], 'logs': [{'path': D + '/logs'}]},
        'actions': [{'id': 'open-saves', 'label': 'Open the save folder', 'open': 'saves'}, {'id': 'open-replays', 'label': 'Open the saved matches', 'open': 'replays'},
                    {'id': 'open-data', 'label': 'Open the settings folder', 'open': 'data'},
                    {'id': 'open-logs', 'label': 'Open the logs folder', 'open': 'logs', 'help': 'Attach the newest to a problem report.'}],
        'looks': {'graphics': 'vulkan' if linux else 'd3d11', 'lines': 480}}

if __name__ == '__main__': sys.stdout.write(json.dumps(manifest('--linux' in sys.argv), indent=2) + '\n')
