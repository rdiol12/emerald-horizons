@ The Nova festival memorial grove (tools/areas/nova.py).
NovaMemorial_MapScripts::
	.byte 0

NovaMemorial_EventScript_Stone::
	msgbox NovaMemorial_Text_Stone, MSGBOX_SIGN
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
	.string "Here, each of them is remembered by\n"
	.string "name. Their families planted trees\l"
	.string "around the field.\p"
	.string "Every winter, red anemones bloom\n"
	.string "here, for the young lives lost.\p"
	.string "May their memory be a blessing.$"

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

NovaMemorial_EventScript_Memorial01::
	msgbox NovaMemorial_Text_Memorial01, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial01:
	.string "SHANI LOUK, 22\p"
	.string "From Srigim. An artist who\n"
	.string "painted, designed clothes and ran\l"
	.string "a small tattoo studio from her\l"
	.string "home.\p"
	.string "She loved music festivals and\n"
	.string "dancing.\p"
	.string "On October 7 she tried to flee the\n"
	.string "festival by car with her partner,\l"
	.string "Orion. They were attacked, and she\l"
	.string "was murdered.\p"
	.string "Her aunt said: “At times, I felt\n"
	.string "she was simply too good for this\l"
	.string "world.”\p"
	.string "May her memory be a blessing.$"

NovaMemorial_EventScript_Memorial02::
	msgbox NovaMemorial_Text_Memorial02, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial02:
	.string "ORION HERNANDEZ RADOUX, 30\p"
	.string "A French-Mexican DJ and event\n"
	.string "producer, born in Morelos, Mexico.\p"
	.string "He fled the festival with his\n"
	.string "partner, Shani, and was murdered.\l"
	.string "His body was taken to Gaza, and\l"
	.string "recovered in May 2024.\p"
	.string "His mother said: “He never went\n"
	.string "looking for a war or anything like\l"
	.string "that, he was pure love.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial03::
	msgbox NovaMemorial_Text_Memorial03, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial03:
	.string "ANER SHAPIRA, 22\p"
	.string "From Jerusalem. He wrote his own\n"
	.string "songs, and painted.\p"
	.string "On October 7 he hid with others in\n"
	.string "a roadside shelter near Re'im.\l"
	.string "Seven times, he threw the\l"
	.string "attackers' grenades back out.\p"
	.string "The eighth exploded in his hand. A\n"
	.string "survivor said: “He saved our\l"
	.string "lives.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial04::
	msgbox NovaMemorial_Text_Memorial04, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial04:
	.string "HERSH GOLDBERG-POLIN, 23\p"
	.string "From Jerusalem. A devoted Hapoel\n"
	.string "Jerusalem fan, who loved music\l"
	.string "festivals and dreamed of traveling\l"
	.string "the world.\p"
	.string "At the festival he lost his left\n"
	.string "arm in an explosion, and was taken\l"
	.string "to Gaza.\p"
	.string "He was murdered in captivity on\n"
	.string "August 29, 2024.\p"
	.string "His mother said: “You charmed\n"
	.string "everyone you ever talked to, old\l"
	.string "or young.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial05::
	msgbox NovaMemorial_Text_Memorial05, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial05:
	.string "NOAM SHAI, 26\p"
	.string "From Kfar Tavor. He studied\n"
	.string "technology management at Bar-Ilan\l"
	.string "University.\p"
	.string "He came to the festival with\n"
	.string "Danielle, his love of six years.\l"
	.string "They planned to marry.\p"
	.string "They were murdered together while\n"
	.string "trying to escape by car. His\l"
	.string "father said: “They were together.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial06::
	msgbox NovaMemorial_Text_Memorial06, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial06:
	.string "DANIELLE WALDMAN, 24\p"
	.string "She loved to dance, and believed,\n"
	.string "like her father, that Jews and\l"
	.string "Arabs could build a future\l"
	.string "together.\p"
	.string "That morning she wrote to her\n"
	.string "family: “Don't worry, everything\l"
	.string "is okay.”\p"
	.string "She and Noam were murdered while\n"
	.string "trying to escape by car.\p"
	.string "Her father said: “Anyone who came\n"
	.string "into contact with her loved her,\l"
	.string "too.”\p"
	.string "May her memory be a blessing.$"

NovaMemorial_EventScript_Memorial07::
	msgbox NovaMemorial_Text_Memorial07, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial07:
	.string "INBAR HAIMAN, 27\p"
	.string "From Petah Tikva. A design student\n"
	.string "and a graffiti artist, who painted\l"
	.string "under the name “Pink.”\p"
	.string "She loved board games and Maccabi\n"
	.string "Haifa.\p"
	.string "At the festival she worked helping\n"
	.string "partygoers who were struggling.\l"
	.string "She was kidnapped and murdered,\l"
	.string "and taken to Gaza. She came home\l"
	.string "in October 2025.\p"
	.string "Her mother said: “She loved people\n"
	.string "without judgment.”\p"
	.string "May her memory be a blessing.$"

NovaMemorial_EventScript_Memorial08::
	msgbox NovaMemorial_Text_Memorial08, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial08:
	.string "OSHER VAKNIN, 35\p"
	.string "From Jerusalem. With his identical\n"
	.string "twin, Michael, he made music as\l"
	.string "“Double Trouble,” and helped\l"
	.string "organize the festival.\p"
	.string "Both brothers were murdered there.\p"
	.string "His wife, Sunny, said: “He was my\n"
	.string "whole life, really.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial09::
	msgbox NovaMemorial_Text_Memorial09, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial09:
	.string "MICHAEL VAKNIN, 35\p"
	.string "From Jerusalem. A music producer\n"
	.string "in Israel's trance scene, who made\l"
	.string "music with his twin brother,\l"
	.string "Osher.\p"
	.string "Together they helped organize the\n"
	.string "festival, and together they were\l"
	.string "murdered there.\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial10::
	msgbox NovaMemorial_Text_Memorial10, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial10:
	.string "LIOR ASULIN, 43\p"
	.string "A soccer striker who scored 176\n"
	.string "goals in twenty years as a pro,\l"
	.string "ten of them with Maccabi Herzliya.\p"
	.string "He went to the festival to\n"
	.string "celebrate his birthday, and was\l"
	.string "murdered there. He left three\l"
	.string "children.\p"
	.string "His brother said: “Always smiling,\n"
	.string "always playful, always laughing,\l"
	.string "always helping.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial11::
	msgbox NovaMemorial_Text_Memorial11, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial11:
	.string "AYELET ARNIN, 22\p"
	.string "From Atzmon. A news editor at Kan,\n"
	.string "the public broadcaster, known for\l"
	.string "being careful, hard-working and\l"
	.string "kind.\p"
	.string "She was murdered while fleeing the\n"
	.string "festival.\p"
	.string "Her aunt said: “A gentle soul,\n"
	.string "full of good.”\p"
	.string "May her memory be a blessing.$"

NovaMemorial_EventScript_Memorial12::
	msgbox NovaMemorial_Text_Memorial12, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial12:
	.string "AWAD DARAWSHE, 23\p"
	.string "From Iksal. A paramedic, working\n"
	.string "at the festival.\p"
	.string "When the attack began, his friends\n"
	.string "begged him to leave. He refused,\l"
	.string "and stayed to treat the wounded.\p"
	.string "He was murdered while caring for\n"
	.string "them. He is remembered as a hero.\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial13::
	msgbox NovaMemorial_Text_Memorial13, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial13:
	.string "ORI DANINO, 25\p"
	.string "From Jerusalem. He loved surfing,\n"
	.string "music, cooking, nature and coffee,\l"
	.string "and planned to study electrical\l"
	.string "engineering.\p"
	.string "He escaped the festival, then\n"
	.string "turned back to save three friends\l"
	.string "he had met the day before. They\l"
	.string "were all kidnapped.\p"
	.string "He was murdered in captivity on\n"
	.string "August 29, 2024.\p"
	.string "His mother said: “Ori was a\n"
	.string "wonderful boy, my support, my best\l"
	.string "friend.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial14::
	msgbox NovaMemorial_Text_Memorial14, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial14:
	.string "ALMOG SARUSI, 27\p"
	.string "From Ra'anana. A civil engineering\n"
	.string "student.\p"
	.string "He was kidnapped while trying to\n"
	.string "save his girlfriend, Shahar Gindi,\l"
	.string "who was murdered.\p"
	.string "He was murdered in captivity on\n"
	.string "August 29, 2024.\p"
	.string "His sister said he knew how to\n"
	.string "give thanks for the little things\l"
	.string "in life.\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial15::
	msgbox NovaMemorial_Text_Memorial15, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial15:
	.string "EDEN YERUSHALMI, 24\p"
	.string "From Tel Aviv. She had just become\n"
	.string "a pilates instructor, and loved\l"
	.string "fashion, animals and her\l"
	.string "motorcycle.\p"
	.string "She was working as a bartender at\n"
	.string "the festival when she was\l"
	.string "kidnapped.\p"
	.string "She was murdered in captivity on\n"
	.string "August 29, 2024.\p"
	.string "Her sister May said: “An amazing\n"
	.string "sister, an amazing friend.”\p"
	.string "May her memory be a blessing.$"

NovaMemorial_EventScript_Memorial16::
	msgbox NovaMemorial_Text_Memorial16, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial16:
	.string "ALEX LOBANOV, 32\p"
	.string "From Ashkelon. The festival's head\n"
	.string "bartender, a husband and father\l"
	.string "who also cared for his parents.\p"
	.string "He was kidnapped to Gaza. His\n"
	.string "wife, Michal, gave birth to their\l"
	.string "second child while he was held\l"
	.string "there.\p"
	.string "He was murdered in captivity in\n"
	.string "2024.\p"
	.string "A friend wrote: “He's the guy who\n"
	.string "worries about everyone else.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial17::
	msgbox NovaMemorial_Text_Memorial17, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial17:
	.string "GUY ILLOUZ, 26\p"
	.string "A sound engineer, who worked with\n"
	.string "some of Israel's best-known\l"
	.string "musicians.\p"
	.string "Fleeing the festival, his car was\n"
	.string "shot at. He hid in a tree, and was\l"
	.string "kidnapped.\p"
	.string "He died in captivity. He came home\n"
	.string "in October 2025.\p"
	.string "His last words to his father:\n"
	.string "“Dad, Dad, I love you.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial18::
	msgbox NovaMemorial_Text_Memorial18, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial18:
	.string "URIEL BARUCH, 35\p"
	.string "From Jerusalem. A father of two,\n"
	.string "who loved music and festivals.\p"
	.string "He was murdered while fleeing the\n"
	.string "festival, and taken to Gaza. He\l"
	.string "came home in October 2025.\p"
	.string "His father-in-law said: “A man of\n"
	.string "joy, happiness and an eternal\l"
	.string "smile.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial19::
	msgbox NovaMemorial_Text_Memorial19, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial19:
	.string "JAKE MARLOWE, 26\p"
	.string "A British-Israeli musician from\n"
	.string "London, who once toured with a UK\l"
	.string "hardcore band.\p"
	.string "He was working security at the\n"
	.string "festival, and was murdered helping\l"
	.string "people escape.\p"
	.string "His father called him “our life's\n"
	.string "masterpiece.”\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial20::
	msgbox NovaMemorial_Text_Memorial20, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial20:
	.string "BEN SHIMONI, 31\p"
	.string "He ran a bar and a late-night\n"
	.string "eatery in Jerusalem, and was part\l"
	.string "of Israel's music scene.\p"
	.string "He drove strangers away from the\n"
	.string "festival to safety, then went back\l"
	.string "for more, twice.\p"
	.string "He saved at least nine people, and\n"
	.string "was murdered on his third trip.\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial21::
	msgbox NovaMemorial_Text_Memorial21, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial21:
	.string "GAYA HALIFA, 24\p"
	.string "From Kiryat Ono. Sweet, smiling\n"
	.string "and bright, she loved music, and\l"
	.string "was about to start studying\l"
	.string "economics.\p"
	.string "She was murdered as she fled the\n"
	.string "festival with friends.\p"
	.string "Her cousin wrote: “The most\n"
	.string "perfect, smiling, pure and kind-\l"
	.string "hearted woman.”\p"
	.string "May her memory be a blessing.$"

NovaMemorial_EventScript_Memorial22::
	msgbox NovaMemorial_Text_Memorial22, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial22:
	.string "EDEN ZECHARYA, 28\p"
	.string "From Rishon Lezion. A dog lover\n"
	.string "with an unforgettable smile.\p"
	.string "She was shot while escaping the\n"
	.string "festival by car, and taken to\l"
	.string "Gaza.\p"
	.string "She came home in December 2023,\n"
	.string "and was buried on what would have\l"
	.string "been her 28th birthday.\p"
	.string "May her memory be a blessing.$"

NovaMemorial_EventScript_Memorial23::
	msgbox NovaMemorial_Text_Memorial23, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial23:
	.string "HANAN YABLONKA, 42\p"
	.string "From Tel Aviv.\p"
	.string "He was murdered while fleeing the\n"
	.string "festival, at a junction near\l"
	.string "Kibbutz Mefalsim, and taken to\l"
	.string "Gaza.\p"
	.string "He came home in May 2024.\p"
	.string "May his memory be a blessing.$"

NovaMemorial_EventScript_Memorial24::
	msgbox NovaMemorial_Text_Memorial24, MSGBOX_SIGN
	end

NovaMemorial_Text_Memorial24:
	.string "SHAI REGEV\p"
	.string "A reporter for the entertainment\n"
	.string "section of the Maariv newspaper.\p"
	.string "She was murdered at the festival.\p"
	.string "May her memory be a blessing.$"

