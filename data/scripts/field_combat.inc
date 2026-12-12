@ Real-time combat on the map (src/field_combat.c).

@ After beating a trainer: their defeated line, then the script that
@ started the fight goes on from where it waited.
FieldCombat_EventScript_TrainerDefeated::
	callnative FieldCombat_BufferDefeatText
	message gStringVar4
	waitmessage
	waitbuttonpress
	closemessage
	callnative FieldCombat_ResumeScript
	end
