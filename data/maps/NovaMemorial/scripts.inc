@ The Nova festival memorial grove (tools/areas/nova.py).
NovaMemorial_MapScripts::
	.byte 0

NovaMemorial_EventScript_Stone::
	msgbox NovaMemorial_Text_Stone, MSGBOX_SIGN
	end

NovaMemorial_EventScript_Pole::
	msgbox NovaMemorial_Text_Pole, MSGBOX_SIGN
	end

NovaMemorial_EventScript_Shelter::
	msgbox NovaMemorial_Text_Shelter, MSGBOX_SIGN
	end

NovaMemorial_EventScript_Butterflies::
	msgbox NovaMemorial_Text_Butterflies, MSGBOX_SIGN
	end

NovaMemorial_EventScript_Leave::
	lockall
	msgbox NovaMemorial_Text_Leave, MSGBOX_YESNO
	goto_if_eq VAR_RESULT, NO, NovaMemorial_EventScript_Stay
	closemessage
	warp MAP_OLDALE_TOWN, 22, 13
	waitstate
	releaseall
	end

NovaMemorial_EventScript_Stay::
	closemessage
	applymovement OBJ_EVENT_ID_PLAYER, NovaMemorial_Movement_StepUp
	waitmovement 0
	releaseall
	end

NovaMemorial_Movement_StepUp:
	walk_up
	step_end

NovaMemorial_Text_Stone:
	.string "THE NOVA FESTIVAL MEMORIAL\p"
	.string "On October 7, 2023, the Nova music\n"
	.string "festival near Re'im was attacked\l"
	.string "at dawn.\p"
	.string "More than 370 people were murdered\n"
	.string "here, and 44 were taken hostage.\p"
	.string "Each pole holds the photo of one of\n"
	.string "them. Their families planted trees\l"
	.string "around the field.\p"
	.string "Every winter, red anemones bloom\n"
	.string "here, for the young lives lost.\p"
	.string "May their memory be a blessing.$"

NovaMemorial_Text_Pole:
	.string "A photo of someone who was murdered\n"
	.string "here, smiling, with a small flag.\p"
	.string "Red anemones rest at the foot of\n"
	.string "the pole.$"

NovaMemorial_Text_Shelter:
	.string "A concrete roadside shelter. People\n"
	.string "hid here that morning.\p"
	.string "Now its walls are covered in photos,\n"
	.string "posters and notes of love.$"

NovaMemorial_Text_Butterflies:
	.string "A cloth painted with forty colorful\n"
	.string "butterflies, for the people taken\l"
	.string "hostage from the festival.$"

NovaMemorial_Text_Leave:
	.string "Go back to OLDALE TOWN?$"

NovaMemorial_EventScript_Pole01::
	msgbox NovaMemorial_Text_Pole01, MSGBOX_SIGN
	end

NovaMemorial_Text_Pole01:
	.string "SHANI LOUK, 22\p"
	.string "Murdered at the Nova music festival\n"
	.string "on October 7, 2023.\p"
	.string "Red anemones rest at the foot of\n"
	.string "the pole.\p"
	.string "May their memory be a blessing.$"

