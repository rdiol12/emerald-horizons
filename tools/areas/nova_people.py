"""The people remembered in the Nova memorial grove (tools/areas/nova.py),
one memorial each, with their stories as public tributes tell them (mostly
the Times of Israel's "Those We Have Lost", with the family's own words).

faith: 'jewish' gets a Star of David; None (no source says) gets a dove.
Nothing about anyone's army service goes here.
"""

PEOPLE = [
    ("SHANI LOUK, 22", 'jewish', [
        "From Srigim. An artist who painted, designed clothes and ran a small tattoo studio from her home.",
        "She loved music festivals and dancing.",
        "On October 7 she tried to flee the festival by car with her partner, Orion. They were attacked, and she was murdered.",
        "Her aunt said: “At times, I felt she was simply too good for this world.”",
    ]),
    ("ORION HERNANDEZ RADOUX, 30", None, [
        "A French-Mexican DJ and event producer, born in Morelos, Mexico.",
        "He fled the festival with his partner, Shani, and was murdered. His body was taken to Gaza, and recovered in May 2024.",
        "His mother said: “He never went looking for a war or anything like that, he was pure love.”",
    ]),
    ("ANER SHAPIRA, 22", 'jewish', [
        "From Jerusalem. He wrote his own songs, and painted.",
        "On October 7 he hid with others in a roadside shelter near Re'im. Seven times, he threw the attackers' grenades back out.",
        "The eighth exploded in his hand. A survivor said: “He saved our lives.”",
    ]),
    ("HERSH GOLDBERG-POLIN, 23", 'jewish', [
        "From Jerusalem. A devoted Hapoel Jerusalem fan, who loved music festivals and dreamed of traveling the world.",
        "At the festival he lost his left arm in an explosion, and was taken to Gaza.",
        "He was murdered in captivity on August 29, 2024.",
        "His mother said: “You charmed everyone you ever talked to, old or young.”",
    ]),
    ("NOAM SHAI, 26", 'jewish', [
        "From Kfar Tavor. He studied technology management at Bar-Ilan University.",
        "He came to the festival with Danielle, his love of six years. They planned to marry.",
        "They were murdered together while trying to escape by car. His father said: “They were together.”",
    ]),
    ("DANIELLE WALDMAN, 24", 'jewish', [
        "She loved to dance, and believed, like her father, that Jews and Arabs could build a future together.",
        "That morning she wrote to her family: “Don't worry, everything is okay.”",
        "She and Noam were murdered while trying to escape by car.",
        "Her father said: “Anyone who came into contact with her loved her, too.”",
    ]),
    ("INBAR HAIMAN, 27", 'jewish', [
        "From Petah Tikva. A design student and a graffiti artist, who painted under the name “Pink.”",
        "She loved board games and Maccabi Haifa.",
        "At the festival she worked helping partygoers who were struggling. She was kidnapped and murdered, and taken to Gaza. She came home in October 2025.",
        "Her mother said: “She loved people without judgment.”",
    ]),
    ("OSHER VAKNIN, 35", 'jewish', [
        "From Jerusalem. With his identical twin, Michael, he made music as “Double Trouble,” and helped organize the festival.",
        "Both brothers were murdered there.",
        "His wife, Sunny, said: “He was my whole life, really.”",
    ]),
    ("MICHAEL VAKNIN, 35", 'jewish', [
        "From Jerusalem. A music producer in Israel's trance scene, who made music with his twin brother, Osher.",
        "Together they helped organize the festival, and together they were murdered there.",
    ]),
    ("LIOR ASULIN, 43", 'jewish', [
        "A soccer striker who scored 176 goals in twenty years as a pro, ten of them with Maccabi Herzliya.",
        "He went to the festival to celebrate his birthday, and was murdered there. He left three children.",
        "His brother said: “Always smiling, always playful, always laughing, always helping.”",
    ]),
    ("AYELET ARNIN, 22", 'jewish', [
        "From Atzmon. A news editor at Kan, the public broadcaster, known for being careful, hard-working and kind.",
        "She was murdered while fleeing the festival.",
        "Her aunt said: “A gentle soul, full of good.”",
    ]),
    ("AWAD DARAWSHE, 23", None, [
        "From Iksal. A paramedic, working at the festival.",
        "When the attack began, his friends begged him to leave. He refused, and stayed to treat the wounded.",
        "He was murdered while caring for them. He is remembered as a hero.",
    ]),
    ("ORI DANINO, 25", 'jewish', [
        "From Jerusalem. He loved surfing, music, cooking, nature and coffee, and planned to study electrical engineering.",
        "He escaped the festival, then turned back to save three friends he had met the day before. They were all kidnapped.",
        "He was murdered in captivity on August 29, 2024.",
        "His mother said: “Ori was a wonderful boy, my support, my best friend.”",
    ]),
    ("ALMOG SARUSI, 27", 'jewish', [
        "From Ra'anana. A civil engineering student.",
        "He was kidnapped while trying to save his girlfriend, Shahar Gindi, who was murdered.",
        "He was murdered in captivity on August 29, 2024.",
        "His sister said he knew how to give thanks for the little things in life.",
    ]),
    ("EDEN YERUSHALMI, 24", 'jewish', [
        "From Tel Aviv. She had just become a pilates instructor, and loved fashion, animals and her motorcycle.",
        "She was working as a bartender at the festival when she was kidnapped.",
        "She was murdered in captivity on August 29, 2024.",
        "Her sister May said: “An amazing sister, an amazing friend.”",
    ]),
    ("ALEX LOBANOV, 32", 'jewish', [
        "From Ashkelon. The festival's head bartender, a husband and father who also cared for his parents.",
        "He was kidnapped to Gaza. His wife, Michal, gave birth to their second child while he was held there.",
        "He was murdered in captivity in 2024.",
        "A friend wrote: “He's the guy who worries about everyone else.”",
    ]),
    ("GUY ILLOUZ, 26", 'jewish', [
        "A sound engineer, who worked with some of Israel's best-known musicians.",
        "Fleeing the festival, his car was shot at. He hid in a tree, and was kidnapped.",
        "He died in captivity. He came home in October 2025.",
        "His last words to his father: “Dad, Dad, I love you.”",
    ]),
    ("URIEL BARUCH, 35", 'jewish', [
        "From Jerusalem. A father of two, who loved music and festivals.",
        "He was murdered while fleeing the festival, and taken to Gaza. He came home in October 2025.",
        "His father-in-law said: “A man of joy, happiness and an eternal smile.”",
    ]),
    ("JAKE MARLOWE, 26", 'jewish', [
        "A British-Israeli musician from London, who once toured with a UK hardcore band.",
        "He was working security at the festival, and was murdered helping people escape.",
        "His father called him “our life's masterpiece.”",
    ]),
    ("BEN SHIMONI, 31", 'jewish', [
        "He ran a bar and a late-night eatery in Jerusalem, and was part of Israel's music scene.",
        "He drove strangers away from the festival to safety, then went back for more, twice.",
        "He saved at least nine people, and was murdered on his third trip.",
    ]),
    ("GAYA HALIFA, 24", 'jewish', [
        "From Kiryat Ono. Sweet, smiling and bright, she loved music, and was about to start studying economics.",
        "She was murdered as she fled the festival with friends.",
        "Her cousin wrote: “The most perfect, smiling, pure and kind-hearted woman.”",
    ]),
    ("EDEN ZECHARYA, 28", 'jewish', [
        "From Rishon Lezion. A dog lover with an unforgettable smile.",
        "She was shot while escaping the festival by car, and taken to Gaza.",
        "She came home in December 2023, and was buried on what would have been her 28th birthday.",
    ]),
    ("HANAN YABLONKA, 42", 'jewish', [
        "From Tel Aviv.",
        "He was murdered while fleeing the festival, at a junction near Kibbutz Mefalsim, and taken to Gaza.",
        "He came home in May 2024.",
    ]),
    ("SHAI REGEV", 'jewish', [
        "A reporter for the entertainment section of the Maariv newspaper.",
        "She was murdered at the festival.",
    ]),
]
