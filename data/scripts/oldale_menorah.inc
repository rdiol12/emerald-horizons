@ Oldale Square's big Hanukkah menorah and the October 7 memorial beside it
@ (sprites: tools/menorah/draw_menorah.py)
OldaleSquare_EventScript_Menorah::
	msgbox OldaleSquare_Text_Menorah, MSGBOX_SIGN
	end

OldaleSquare_EventScript_MemorialStone::
	msgbox OldaleSquare_Text_MemorialStone, MSGBOX_SIGN
	end

OldaleSquare_EventScript_RibbonPost::
	msgbox OldaleSquare_Text_RibbonPost, MSGBOX_SIGN
	end

OldaleSquare_Text_Menorah:
	.string "A big HANUKKAH menorah stands in the\n"
	.string "middle of the square.\p"
	.string "The SHAMASH, the raised candle in the\n"
	.string "middle, lights the other eight.\p"
	.string "Its flames shine over Oldale, a light\n"
	.string "against the dark.$"

OldaleSquare_Text_MemorialStone:
	.string "OCTOBER 7, 2023\p"
	.string "In memory of the people who were\n"
	.string "murdered that day, and of those\l"
	.string "who were taken from their homes.\p"
	.string "The yellow ribbons are for them.\n"
	.string "We remember.\p"
	.string "May their memory be a blessing.$"

OldaleSquare_Text_RibbonPost:
	.string "A yellow ribbon, tied in memory of\n"
	.string "October 7.$"
