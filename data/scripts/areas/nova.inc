@ The guide to the Nova festival memorial grove, in Oldale Square
@ (tools/areas/nova.py).
OldaleSquare_EventScript_NovaGuide::
	lock
	faceplayer
	msgbox OldaleSquare_Text_NovaGuideAsk, MSGBOX_YESNO
	goto_if_eq VAR_RESULT, NO, OldaleSquare_EventScript_NovaGuideNo
	msgbox OldaleSquare_Text_NovaGuideGo, MSGBOX_DEFAULT
	closemessage
	warp MAP_NOVA_MEMORIAL, 16, 23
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
