@ Typing a chat line in game: SELECT on the emote wheel (src/emote_wheel.c).
@ The line shows in a balloon above the player (src/player_chat.c).

PlayerChat_EventScript_Type::
	lockall
	fadescreen FADE_TO_BLACK
	callnative PlayerChat_OpenKeyboard, waitstate=1
	callnative PlayerChat_SendTyped
	releaseall
	end
