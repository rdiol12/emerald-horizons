"""The Nova festival memorial grove: a recreation of the memorial site at
the Nova music festival grounds near Re'im, where more than 370 people were
murdered and 44 taken hostage on October 7, 2023.

As the real site is today: a dusty field ringed by trees, with a memorial
for each person (a symbol of their faith, red anemones at its foot) that
tells their story when read, a circle of red flowers, the concrete roadside shelter covered
in posters, and a cloth of forty painted butterflies for those taken
hostage. A guide by the October 7 stones in Oldale Square takes you there;
walking back down the path takes you home.

Sprites are drawn by tools/menorah/draw_menorah.py.

    python3 tools/areas/nova.py

It shows no map name and shares Oldale's map section: the map section
table is full (its ids are u8).
"""
import sys, os, textwrap
sys.path.insert(0, os.path.dirname(__file__))
from build import *
from nova_people import PEOPLE
from styles import town, SAND

NAME = 'NovaMemorial'
W, H = 32, 26
ARRIVE = (16, 23)
OLDALE_GUIDE = (22, 12)       # the guide in Oldale Square
OLDALE_RETURN = (22, 13)      # where you come back to

a = Area(NAME, W, H, town(), fill='T')

# --- terrain ------------------------------------------------------------
a.ellipse(16, 13, 14.5, 11.5, '.')
a.rect(15, 20, 3, 6, '.')                 # the path in, from the south
a.rect(5, 8, 22, 13, 'S')                 # the dusty field of poles
a.snap_trees()
a.autotile3('S', SAND)
for y in range(H):                        # plain grass everywhere else open
    for x in range(W):
        if a.grid[y][x] == '.' and (x, y) not in a.fixed:
            a.tile(x, y, 0x001)
# A circle of red flowers on the grass above the field.
for x in range(12, 21):
    for y in range(2, 8):
        d = ((x + .5 - 16.5) / 3.2) ** 2 + ((y + .5 - 5) / 2.4) ** 2
        if 0.45 <= d <= 1.1:
            a.tile(x, y, 0x004)
for x in (3, 4, 27, 28):
    for y in (12, 15, 18):
        a.tile(x, y, 0x004)

# --- events -------------------------------------------------------------
# One memorial for each person (tools/areas/nova_people.py): a Star of David,
# or a dove where no source gives their faith. Reading it tells their story.
COLS = (7, 10, 13, 19, 22, 25)
ROWS = (10, 13, 16, 19)
SLOTS = [(x, y) for y in ROWS for x in COLS]
assert len(PEOPLE) <= len(SLOTS)
for i, ((who, faith, story), (x, y)) in enumerate(zip(PEOPLE, SLOTS)):
    gfx = 'OBJ_EVENT_GFX_NOVA_STAR' if faith == 'jewish' else 'OBJ_EVENT_GFX_NOVA_DOVE'
    a.obj(gfx, x, y, f'{NAME}_EventScript_Memorial{i + 1:02d}', 'MOVEMENT_TYPE_NONE')


def message(paragraphs, width=34):
    """Message box text: a page for each paragraph, two lines a page (longer
    paragraphs scroll on)."""
    out = []
    for n, para in enumerate(paragraphs):
        lines = textwrap.wrap(para, width)
        for k, line in enumerate(lines):
            end = '\\n' if k == 0 else '\\l'
            if k == len(lines) - 1:
                end = '$' if n == len(paragraphs) - 1 else '\\p'
            out.append(f'\t.string "{line}{end}"')
    return '\n'.join(out)


WOMEN = {'SHANI LOUK', 'DANIELLE WALDMAN', 'INBAR HAIMAN', 'AYELET ARNIN', 'EDEN YERUSHALMI',
         'GAYA HALIFA', 'EDEN ZECHARYA', 'SHAI REGEV'}


def pronoun(who):
    return 'her' if who.split(',')[0] in WOMEN else 'his'


def memorial_scripts():
    text = ''
    for i, (who, faith, story) in enumerate(PEOPLE):
        n = f'{i + 1:02d}'
        text += (f'{NAME}_EventScript_Memorial{n}::\n\tmsgbox {NAME}_Text_Memorial{n}, MSGBOX_SIGN\n\tend\n\n'
                 f'{NAME}_Text_Memorial{n}:\n' + message([who] + story + [f'May {pronoun(who)} memory be a blessing.']) + '\n\n')
    return text


a.obj('OBJ_EVENT_GFX_NOVA_SHELTER', 7, 5, f'{NAME}_EventScript_Shelter', 'MOVEMENT_TYPE_NONE')
a.obj('OBJ_EVENT_GFX_NOVA_BUTTERFLIES', 24, 5, f'{NAME}_EventScript_Butterflies', 'MOVEMENT_TYPE_NONE')
a.obj('OBJ_EVENT_GFX_MEMORIAL_STONE', 19, 22, f'{NAME}_EventScript_Stone', 'MOVEMENT_TYPE_NONE')
a.obj('OBJ_EVENT_GFX_RIBBON_POST', 14, 21, 'OldaleSquare_EventScript_RibbonPost', 'MOVEMENT_TYPE_NONE')
# Walking back down the path goes home to Oldale.
for x in (15, 16, 17):
    a.coord(x, 25, f'{NAME}_EventScript_Leave')

SCRIPTS = rf'''
@ The Nova festival memorial grove (tools/areas/nova.py).
{NAME}_MapScripts::
	.byte 0

{NAME}_EventScript_Stone::
	msgbox {NAME}_Text_Stone, MSGBOX_SIGN
	end

{NAME}_EventScript_Shelter::
	msgbox {NAME}_Text_Shelter, MSGBOX_SIGN
	end

{NAME}_EventScript_Butterflies::
	msgbox {NAME}_Text_Butterflies, MSGBOX_SIGN
	end

{NAME}_EventScript_Leave::
	lockall
	msgbox {NAME}_Text_Leave, MSGBOX_YESNO
	goto_if_eq VAR_RESULT, NO, {NAME}_EventScript_Stay
	closemessage
	warp MAP_OLDALE_TOWN, {OLDALE_RETURN[0]}, {OLDALE_RETURN[1]}
	waitstate
	releaseall
	end

{NAME}_EventScript_Stay::
	closemessage
	applymovement OBJ_EVENT_ID_PLAYER, {NAME}_Movement_StepUp
	waitmovement 0
	releaseall
	end

{NAME}_Movement_StepUp:
	walk_up
	step_end

{NAME}_Text_Stone:
	.string "THE NOVA FESTIVAL MEMORIAL\p"
	.string "On October 7, 2023, the Nova music\n"
	.string "festival near Re'im was attacked\l"
	.string "at dawn.\p"
	.string "More than 370 people were murdered\n"
	.string "here, and 44 were taken hostage.\p"
	.string "Here, each of them is remembered by\n"
	.string "name. Their families planted trees\l"
	.string "around the field.\p"
	.string "Every winter, red anemones bloom\n"
	.string "here, for the young lives lost.\p"
	.string "May their memory be a blessing.$"

{NAME}_Text_Shelter:
	.string "A concrete roadside shelter. People\n"
	.string "hid here that morning.\p"
	.string "Now its walls are covered in photos,\n"
	.string "posters and notes of love.$"

{NAME}_Text_Butterflies:
	.string "A cloth painted with forty colorful\n"
	.string "butterflies, for the people taken\l"
	.string "hostage from the festival.$"

{NAME}_Text_Leave:
	.string "Go back to OLDALE TOWN?$"

''' + memorial_scripts()

a.write(map_id='MAP_NOVA_MEMORIAL', layout_id='LAYOUT_NOVA_MEMORIAL', music='MUS_LILYCOVE_MUSEUM',
        mapsec='MAPSEC_OLDALE_TOWN', mapsec_name='OLDALE TOWN', weather='WEATHER_NONE', show_name=False,
        scripts=SCRIPTS, allow_cycling=False, allow_running=False)

# The guide in Oldale Square, by the October 7 stones.
add_object('OldaleTown', npc('OBJ_EVENT_GFX_WOMAN_2', OLDALE_GUIDE[0], OLDALE_GUIDE[1],
                             'OldaleSquare_EventScript_NovaGuide', move='MOVEMENT_TYPE_FACE_RIGHT'))
register_script_file('nova', rf'''
@ The guide to the Nova festival memorial grove, in Oldale Square
@ (tools/areas/nova.py).
OldaleSquare_EventScript_NovaGuide::
	lock
	faceplayer
	msgbox OldaleSquare_Text_NovaGuideAsk, MSGBOX_YESNO
	goto_if_eq VAR_RESULT, NO, OldaleSquare_EventScript_NovaGuideNo
	msgbox OldaleSquare_Text_NovaGuideGo, MSGBOX_DEFAULT
	closemessage
	warp MAP_NOVA_MEMORIAL, {ARRIVE[0]}, {ARRIVE[1]}
	waitstate
	release
	end

OldaleSquare_EventScript_NovaGuideNo::
	msgbox OldaleSquare_Text_NovaGuideNo, MSGBOX_DEFAULT
	release
	end

OldaleSquare_Text_NovaGuideAsk:
	.string "I look after the memorial grove for\n"
	.string "the Nova music festival.\p"
	.string "Would you like to visit it?$"

OldaleSquare_Text_NovaGuideGo:
	.string "Come. Walk quietly, and take your\n"
	.string "time with each of them.$"

OldaleSquare_Text_NovaGuideNo:
	.string "Whenever you're ready. They are\n"
	.string "remembered here every day.$"
''')
print('ok')
