#!/usr/bin/env python3
"""Checks cities the way London was checked: city_check.py CITY... [--only import,survey,search,hours,routes,transit]
Raw data: engine/build/city/CITY.osm.pbf (BBBike extracts). Results: engine/build/city/CITY.txt, and one line per city here."""
import argparse, json, math, pathlib, random, subprocess, sys, time, unicodedata, urllib.request, os
R = pathlib.Path(__file__).resolve().parent.parent; D = R / "engine/build/city"; V = os.environ.get("VIARO", str(R / "engine/build/viaro")); sys.path.insert(0, str(R / "tools"))
# centre, time zone, a second place for trains and buses, places with their position to be found by name
C = {
 "Berlin": (52.517, 13.389, "Europe/Berlin", (52.4229, 13.2215), {"Alexanderplatz": (52.5219, 13.4132), "Brandenburger Tor": (52.5163, 13.3777), "Berlin Hauptbahnhof": (52.5251, 13.3694), "Flughafen BER": (52.3647, 13.5100), "KaDeWe": (52.5017, 13.3410)}),
 "Paris": (48.8566, 2.3522, "Europe/Paris", (48.8918, 2.2380), {"Tour Eiffel": (48.8583, 2.2945), "Gare du Nord": (48.8809, 2.3553), "Champs-Elysées": (48.8698, 2.3076), "Louvre": (48.8606, 2.3376), "Aéroport Charles de Gaulle": (49.0097, 2.5479)}),
 "Madrid": (40.4168, -3.7038, "Europe/Madrid", (40.4722, -3.6827), {"Puerta del Sol": (40.4169, -3.7035), "Atocha": (40.4065, -3.6895), "Museo del Prado": (40.4138, -3.6921), "Santiago Bernabeu": (40.4531, -3.6883), "Aeropuerto Barajas": (40.4719, -3.5626)}),
 "Wien": (48.2082, 16.3738, "Europe/Vienna", (48.1850, 16.3122), {"Stephansdom": (48.2085, 16.3731), "Schönbrunn": (48.1845, 16.3122), "Wien Hauptbahnhof": (48.1852, 16.3763), "Flughafen Wien": (48.1103, 16.5697), "Prater": (48.2166, 16.3959)}),
 "Bruessel": (50.8467, 4.3525, "Europe/Brussels", (50.8948, 4.3415), {"Grand-Place": (50.8467, 4.3525), "Grote Markt": (50.8467, 4.3525), "Atomium": (50.8949, 4.3415), "Gare du Midi": (50.8358, 4.3361), "Brussels Airport": (50.9014, 4.4844)}),
 "Amsterdam": (52.3728, 4.8936, "Europe/Amsterdam", (52.3143, 4.9419), {"Amsterdam Centraal": (52.3789, 4.9003), "Rijksmuseum": (52.3600, 4.8852), "Dam": (52.3731, 4.8926), "Schiphol": (52.3105, 4.7683), "Johan Cruijff Arena": (52.3143, 4.9419)}),
 "Warsaw": (52.2297, 21.0122, "Europe/Warsaw", (52.1657, 20.9671), {"Palac Kultury": (52.2318, 21.0060), "Warszawa Centralna": (52.2288, 21.0032), "Lotnisko Chopina": (52.1657, 20.9671), "Zamek Królewski": (52.2479, 21.0152), "Stadion Narodowy": (52.2395, 21.0458)}),
 "Prag": (50.0755, 14.4378, "Europe/Prague", (50.1008, 14.2600), {"Karlův most": (50.0865, 14.4114), "Hlavní nádraží": (50.0830, 14.4353), "Václavské náměstí": (50.0813, 14.4279), "Pražský hrad": (50.0911, 14.4016), "Letiště Václava Havla": (50.1008, 14.2600)}),
 "Budapest": (47.4979, 19.0402, "Europe/Budapest", (47.4390, 19.2523), {"Keleti pályaudvar": (47.5003, 19.0840), "Országház": (47.5070, 19.0456), "Hősök tere": (47.5149, 19.0779), "Deák Ferenc tér": (47.4974, 19.0545), "Liszt Ferenc repülőtér": (47.4390, 19.2523)}),
 "Lisbon": (38.7223, -9.1393, "Europe/Lisbon", (38.7681, -9.0987), {"Rossio": (38.7139, -9.1394), "Torre de Belém": (38.6916, -9.2160), "Oriente": (38.7681, -9.0987), "Aeroporto de Lisboa": (38.7742, -9.1342), "Castelo de São Jorge": (38.7139, -9.1335)}),
 "Copenhagen": (55.6761, 12.5683, "Europe/Copenhagen", (55.6302, 12.6493), {"Københavns Hovedbanegård": (55.6727, 12.5646), "Nyhavn": (55.6797, 12.5910), "Tivoli": (55.6737, 12.5681), "Københavns Lufthavn": (55.6180, 12.6508), "Rådhuspladsen": (55.6759, 12.5695)}),
 "Stockholm": (59.3293, 18.0686, "Europe/Stockholm", (59.4030, 17.9447), {"Gamla stan": (59.3250, 18.0707), "Stockholm Centralstation": (59.3300, 18.0580), "Vasamuseet": (59.3280, 18.0914), "Avicii Arena": (59.2936, 18.0833), "Slussen": (59.3195, 18.0722)}),
 "Oslo": (59.9139, 10.7522, "Europe/Oslo", (59.9640, 10.6670), {"Oslo S": (59.9109, 10.7527), "Operahuset": (59.9075, 10.7531), "Holmenkollen": (59.9640, 10.6670), "Vigelandsparken": (59.9270, 10.7008), "Karl Johans gate": (59.9133, 10.7389)}),
 "Helsinki": (60.1699, 24.9384, "Europe/Helsinki", (60.3172, 24.9633), {"Rautatieasema": (60.1719, 24.9414), "Senaatintori": (60.1695, 24.9524), "Suomenlinna": (60.1454, 24.9881), "Helsinki-Vantaan lentoasema": (60.3172, 24.9633), "Kamppi": (60.1688, 24.9316)}),
 "Dublin": (53.3498, -6.2603, "Europe/Dublin", (53.4264, -6.2499), {"Trinity College": (53.3438, -6.2546), "Heuston": (53.3465, -6.2923), "Temple Bar": (53.3455, -6.2642), "Dublin Airport": (53.4264, -6.2499), "Guinness Storehouse": (53.3419, -6.2867)}),
 "Rome": (41.9028, 12.4964, "Europe/Rome", (41.7950, 12.2500), {"Colosseo": (41.8902, 12.4922), "Stazione Termini": (41.9010, 12.5018), "Fontana di Trevi": (41.9009, 12.4833), "Aeroporto di Fiumicino": (41.7950, 12.2500), "Piazza Navona": (41.8992, 12.4731)}),
 "Athens": (37.9755, 23.7348, "Europe/Athens", (37.9364, 23.9445), {"Ακρόπολη": (37.9715, 23.7267), "Πλατεία Συντάγματος": (37.9755, 23.7348), "Acropolis": (37.9715, 23.7267), "Αεροδρόμιο Ελευθέριος Βενιζέλος": (37.9364, 23.9445)}),
 "Bucharest": (44.4268, 26.1025, "Europe/Bucharest", (44.5711, 26.0850), {"Gara de Nord": (44.4469, 26.0745), "Palatul Parlamentului": (44.4275, 26.0873), "Piața Unirii": (44.4268, 26.1025), "Aeroportul Henri Coandă": (44.5711, 26.0850)}),
 "Belgrade": (44.8125, 20.4612, "Europe/Belgrade", (44.8184, 20.3091), {"Трг републике": (44.8163, 20.4602), "Калемегдан": (44.8231, 20.4502), "Aerodrom Nikola Tesla": (44.8184, 20.3091)}),
 "Bern": (46.948, 7.4474, "Europe/Zurich", (46.9130, 7.5000), {"Zytglogge": (46.9480, 7.4478), "Bahnhof Bern": (46.9490, 7.4390), "Bundeshaus": (46.9466, 7.4443)}),
 "Zagreb": (45.8131, 15.9772, "Europe/Zagreb", (45.7400, 16.0680), {"Glavni kolodvor": (45.8047, 15.9789), "Trg bana Jelačića": (45.8131, 15.9772), "Zračna luka": (45.7400, 16.0680)}),
 "Ljubljana": (46.0511, 14.5051, "Europe/Ljubljana", (46.0580, 14.5100), {"Prešernov trg": (46.0514, 14.5061), "Ljubljanski grad": (46.0489, 14.5085)}),
 "Sofia": (42.6977, 23.3219, "Europe/Sofia", (42.6890, 23.4110), {"Централна гара": (42.7123, 23.3210), "Народен театър": (42.6943, 23.3261), "Летище София": (42.6890, 23.4110)}),
 "Riga": (56.9496, 24.1052, "Europe/Riga", (56.9236, 23.9711), {"Brīvības piemineklis": (56.9515, 24.1133), "Lidosta Rīga": (56.9236, 23.9711)}),
 "Tallinn": (59.4370, 24.7536, "Europe/Tallinn", (59.4133, 24.8328), {"Balti jaam": (59.4402, 24.7374), "Raekoja plats": (59.4370, 24.7453)}),
 "Luxemburg": (49.6116, 6.1319, "Europe/Luxembourg", (49.6260, 6.2110), {"Gare de Luxembourg": (49.6000, 6.1339), "Place d'Armes": (49.6113, 6.1290)}),
 "Kiew": (50.4501, 30.5234, "Europe/Kyiv", (50.4010, 30.4510), {"Майдан Незалежності": (50.4500, 30.5240), "Софійський собор": (50.4529, 30.5143), "Хрещатик": (50.4470, 30.5220)}),
 "Istanbul": (41.0082, 28.9784, "Europe/Istanbul", (41.0430, 29.0070), {"Taksim Meydanı": (41.0370, 28.9850), "Ayasofya": (41.0086, 28.9802), "Galata Kulesi": (41.0256, 28.9742)}),
 "WashingtonDC": (38.8951, -77.0364, "America/New_York", (38.8512, -77.0402), {"White House": (38.8977, -77.0365), "Union Station": (38.8973, -77.0063), "Lincoln Memorial": (38.8893, -77.0502), "Pentagon": (38.8710, -77.0560)}),
 "Ottawa": (45.4215, -75.6972, "America/Toronto", (45.3192, -75.6692), {"Parliament Hill": (45.4236, -75.7009), "Rideau Centre": (45.4255, -75.6920)}),
 "MexicoCity": (19.4326, -99.1332, "America/Mexico_City", (19.4361, -99.0719), {"Zócalo": (19.4326, -99.1332), "Palacio de Bellas Artes": (19.4352, -99.1412), "Ángel de la Independencia": (19.4270, -99.1677)}),
 "Tokyo": (35.6812, 139.7671, "Asia/Tokyo", (35.6580, 139.7016), {"東京駅": (35.6812, 139.7671), "渋谷駅": (35.6580, 139.7016), "Shibuya": (35.6580, 139.7016), "東京タワー": (35.6586, 139.7454)}),
 "Seoul": (37.5665, 126.9780, "Asia/Seoul", (37.4979, 127.0276), {"서울역": (37.5547, 126.9707), "강남역": (37.4979, 127.0276), "Gyeongbokgung": (37.5796, 126.9770)}),
 "Canberra": (-35.2809, 149.1300, "Australia/Sydney", (-35.3052, 149.1934), {"Parliament House": (-35.3082, 149.1244), "Australian War Memorial": (-35.2809, 149.1489)}),
 "Singapore": (1.2903, 103.8520, "Asia/Singapore", (1.3592, 103.9894), {"Changi Airport": (1.3592, 103.9894), "Marina Bay Sands": (1.2834, 103.8607), "Orchard Road": (1.3040, 103.8330)}),
 "Bangkok": (13.7563, 100.5018, "Asia/Bangkok", (13.7460, 100.5340), {"วัดพระแก้ว": (13.7514, 100.4925), "Siam Paragon": (13.7460, 100.5347), "Wat Arun": (13.7437, 100.4889)}),
 "Cairo": (30.0444, 31.2357, "Africa/Cairo", (30.0626, 31.2497), {"ميدان التحرير": (30.0444, 31.2357), "المتحف المصري": (30.0478, 31.2336)}),
 "NewDelhi": (28.6139, 77.2090, "Asia/Kolkata", (28.6562, 77.2410), {"India Gate": (28.6129, 77.2295), "Connaught Place": (28.6315, 77.2167), "Red Fort": (28.6562, 77.2410)}),
 "BuenosAires": (-34.6037, -58.3816, "America/Argentina/Buenos_Aires", (-34.5875, -58.3974), {"Obelisco": (-34.6037, -58.3816), "Plaza de Mayo": (-34.6083, -58.3712), "Teatro Colón": (-34.6011, -58.3831)}),
 "Santiago": (-33.4372, -70.6506, "America/Santiago", (-33.4180, -70.6060), {"Plaza de Armas": (-33.4378, -70.6505), "La Moneda": (-33.4430, -70.6538)}),
 "Jerusalem": (31.7784, 35.2066, "Asia/Jerusalem", (31.7890, 35.2030), {"הכותל המערבי": (31.7767, 35.2345), "Yad Vashem": (31.7742, 35.1754)}),
 "Zuerich": (47.3769, 8.5417, "Europe/Zurich", (47.4504, 8.5617), {"Zürich HB": (47.3779, 8.5403), "Flughafen Zürich": (47.4504, 8.5617), "Grossmünster": (47.3701, 8.5441)}),
 "Genf": (46.2044, 6.1432, "Europe/Zurich", (46.2310, 6.1090), {"Jet d'Eau": (46.2074, 6.1559), "Gare Cornavin": (46.2102, 6.1424), "Palais des Nations": (46.2266, 6.1405)}),
 "Basel": (47.5596, 7.5886, "Europe/Zurich", (47.5672, 7.6070), {"Basel SBB": (47.5474, 7.5896), "Basler Münster": (47.5565, 7.5925)}),
 "Hamburg": (53.5511, 9.9937, "Europe/Berlin", (53.6323, 10.0060), {"Elbphilharmonie": (53.5413, 9.9841), "Hauptbahnhof": (53.5528, 10.0067), "Flughafen Hamburg": (53.6323, 10.0060)}),
 "Muenchen": (48.1374, 11.5755, "Europe/Berlin", (48.2188, 11.6247), {"Marienplatz": (48.1374, 11.5755), "Allianz Arena": (48.2188, 11.6247), "Hauptbahnhof": (48.1402, 11.5600)}),
 "Koeln": (50.9375, 6.9603, "Europe/Berlin", (50.8790, 7.1200), {"Kölner Dom": (50.9413, 6.9583), "Köln Messe/Deutz": (50.9410, 6.9745)}),
 "Frankfurt": (50.1109, 8.6821, "Europe/Berlin", (50.0510, 8.5710), {"Römerberg": (50.1105, 8.6821), "Hauptbahnhof": (50.1070, 8.6632), "Messe Frankfurt": (50.1120, 8.6480)}),
 "Barcelona": (41.3870, 2.1701, "Europe/Madrid", (41.4036, 2.1744), {"Sagrada Família": (41.4036, 2.1744), "Plaça de Catalunya": (41.3870, 2.1701), "Camp Nou": (41.3809, 2.1228), "Estació de Sants": (41.3790, 2.1400)}),
 "Turin": (45.0703, 7.6869, "Europe/Rome", (45.0320, 7.6650), {"Mole Antonelliana": (45.0690, 7.6932), "Porta Nuova": (45.0620, 7.6785), "Piazza Castello": (45.0710, 7.6855)}),
 "Lyon": (45.7640, 4.8357, "Europe/Paris", (45.7605, 4.8597), {"Gare de Lyon Part-Dieu": (45.7605, 4.8597), "Place Bellecour": (45.7578, 4.8320)}),
 "Marseille": (43.2965, 5.3698, "Europe/Paris", (43.2698, 5.3959), {"Vieux Port": (43.2951, 5.3740), "Gare Saint-Charles": (43.3027, 5.3804), "Stade Vélodrome": (43.2698, 5.3959)}),
 "Manchester": (53.4808, -2.2426, "Europe/London", (53.4631, -2.2913), {"Old Trafford": (53.4631, -2.2913), "Piccadilly Station": (53.4774, -2.2309)}),
 "Birmingham": (52.4797, -1.9027, "Europe/London", (52.4500, -1.9306), {"New Street Station": (52.4778, -1.8990), "Bullring": (52.4776, -1.8940)}),
 "Edinburgh": (55.9533, -3.1883, "Europe/London", (55.9500, -3.3725), {"Edinburgh Castle": (55.9486, -3.1999), "Waverley Station": (55.9520, -3.1900)}),
 "Rotterdam": (51.9225, 4.4792, "Europe/Amsterdam", (51.8939, 4.5231), {"Rotterdam Centraal": (51.9244, 4.4699), "Markthal": (51.9200, 4.4867), "Erasmusbrug": (51.9090, 4.4870)}),
 "Antwerpen": (51.2194, 4.4025, "Europe/Brussels", (51.2172, 4.4211), {"Antwerpen-Centraal": (51.2172, 4.4211), "Grote Markt": (51.2213, 4.3997)}),
 "Cracow": (50.0619, 19.9369, "Europe/Warsaw", (50.0777, 19.7848), {"Wawel": (50.0540, 19.9354), "Rynek Główny": (50.0619, 19.9369), "Kraków Główny": (50.0676, 19.9475)}),
 "Porto": (41.1496, -8.6110, "Europe/Lisbon", (41.1617, -8.5836), {"Estação de São Bento": (41.1456, -8.6106), "Estádio do Dragão": (41.1617, -8.5836)}),
 "NewYork": (40.7580, -73.9855, "America/New_York", (40.6413, -73.7781), {"Times Square": (40.7580, -73.9855), "Empire State Building": (40.7484, -73.9857), "Grand Central": (40.7527, -73.9772), "JFK Airport": (40.6413, -73.7781), "Brooklyn Bridge": (40.7061, -73.9969)}),
 "LosAngeles": (34.0522, -118.2437, "America/Los_Angeles", (34.1016, -118.3387), {"Union Station": (34.0562, -118.2365), "Griffith Observatory": (34.1184, -118.3004), "LAX": (33.9425, -118.4081)}),
 "Chicago": (41.8819, -87.6278, "America/Chicago", (41.9484, -87.6553), {"Willis Tower": (41.8789, -87.6359), "Wrigley Field": (41.9484, -87.6553), "O'Hare": (41.9786, -87.9048)}),
 "SanFrancisco": (37.7793, -122.4193, "America/Los_Angeles", (37.6164, -122.3860), {"Ferry Building": (37.7955, -122.3937), "Golden Gate Bridge": (37.8199, -122.4783), "Coit Tower": (37.8024, -122.4058)}),
 "Toronto": (43.6532, -79.3832, "America/Toronto", (43.7615, -79.4111), {"CN Tower": (43.6426, -79.3871), "Union Station": (43.6453, -79.3806), "Pearson Airport": (43.6777, -79.6248)}),
 "Montreal": (45.5019, -73.5674, "America/Toronto", (45.5579, -73.5515), {"Gare Centrale": (45.5000, -73.5666), "Stade olympique": (45.5579, -73.5515)}),
 "Sydney": (-33.8688, 151.2093, "Australia/Sydney", (-33.9461, 151.1772), {"Sydney Opera House": (-33.8568, 151.2153), "Central Station": (-33.8832, 151.2070), "Sydney Harbour Bridge": (-33.8523, 151.2108)}),
 "Melbourne": (-37.8136, 144.9631, "Australia/Melbourne", (-37.8679, 144.9740), {"Flinders Street Station": (-37.8183, 144.9671), "Federation Square": (-37.8180, 144.9691)}),
 "RiodeJaneiro": (-22.9068, -43.1729, "America/Sao_Paulo", (-22.9711, -43.1822), {"Cristo Redentor": (-22.9519, -43.2105), "Maracanã": (-22.9121, -43.2302), "Pão de Açúcar": (-22.9493, -43.1546)}),
 "Lima": (-12.0464, -77.0428, "America/Lima", (-12.1219, -77.0297), {"Plaza Mayor": (-12.0459, -77.0305), "Huaca Pucllana": (-12.1110, -77.0338), "Aeropuerto Jorge Chávez": (-12.0219, -77.1143)}),
 "Bogota": (4.6533, -74.0836, "America/Bogota", (4.6762, -74.0480), {"Museo del Oro": (4.6019, -74.0720), "Plaza de Bolívar": (4.5981, -74.0760), "Aeropuerto El Dorado": (4.7016, -74.1469)}),
 "Montevideo": (-34.9011, -56.1645, "America/Montevideo", (-34.8941, -56.1520), {"Plaza Independencia": (-34.9067, -56.1998), "Estadio Centenario": (-34.8945, -56.1528)}),
 "Curitiba": (-25.4284, -49.2733, "America/Sao_Paulo", (-25.4420, -49.2390), {"Museu Oscar Niemeyer": (-25.4100, -49.2670), "Jardim Botânico": (-25.4430, -49.2390)}),
 "PortoAlegre": (-30.0346, -51.2177, "America/Sao_Paulo", (-29.9940, -51.1710), {"Mercado Público": (-30.0276, -51.2280), "Aeroporto Salgado Filho": (-29.9935, -51.1754)}),
 "Leeds": (53.7997, -1.5492, "Europe/London", (53.8190, -1.5760), {"Leeds railway station": (53.7950, -1.5480), "Elland Road": (53.7778, -1.5722)}),
 "Liverpool": (53.4084, -2.9916, "Europe/London", (53.4300, -2.9600), {"Anfield": (53.4308, -2.9608), "Lime Street": (53.4076, -2.9777)}),
 "Glasgow": (55.8609, -4.2514, "Europe/London", (55.8720, -4.2890), {"Kelvingrove Art Gallery": (55.8686, -4.2906), "Glasgow Central": (55.8590, -4.2577)}),
 "Bristol": (51.4545, -2.5879, "Europe/London", (51.4640, -2.6100), {"Temple Meads": (51.4491, -2.5810), "Clifton Suspension Bridge": (51.4549, -2.6279)}),
 "Goeteborg": (57.7089, 11.9746, "Europe/Stockholm", (57.6960, 11.9870), {"Liseberg": (57.6950, 11.9920), "Göteborgs centralstation": (57.7089, 11.9733)}),
 "Malmoe": (55.6050, 13.0038, "Europe/Stockholm", (55.5630, 12.9760), {"Turning Torso": (55.6133, 12.9764), "Malmö centralstation": (55.6093, 13.0007)}),
 "Stuttgart": (48.7758, 9.1829, "Europe/Berlin", (48.7930, 9.2330), {"Schlossplatz": (48.7786, 9.1797), "Mercedes-Benz Museum": (48.7880, 9.2340)}),
 "Duesseldorf": (51.2277, 6.7735, "Europe/Berlin", (51.2610, 6.7340), {"Rheinturm": (51.2179, 6.7618), "Düsseldorf Hauptbahnhof": (51.2200, 6.7940)}),
 "Leipzig": (51.3397, 12.3731, "Europe/Berlin", (51.3120, 12.4130), {"Völkerschlachtdenkmal": (51.3123, 12.4133), "Leipzig Hauptbahnhof": (51.3455, 12.3814)}),
 "Dresden": (51.0504, 13.7373, "Europe/Berlin", (51.0400, 13.7900), {"Zwinger": (51.0530, 13.7337), "Dresden Hauptbahnhof": (51.0404, 13.7322)}),
 "Nuernberg": (49.4521, 11.0767, "Europe/Berlin", (49.4310, 11.1200), {"Kaiserburg": (49.4578, 11.0757), "Nürnberg Hauptbahnhof": (49.4455, 11.0826)}),
 "Hannover": (52.3759, 9.7320, "Europe/Berlin", (52.3910, 9.6990), {"Hannover Hauptbahnhof": (52.3765, 9.7410), "Maschsee": (52.3530, 9.7440)}),
 "Bremen": (53.0793, 8.8017, "Europe/Berlin", (53.0660, 8.8370), {"Weserstadion": (53.0664, 8.8376), "Bremen Hauptbahnhof": (53.0830, 8.8137)}),
 "Dortmund": (51.5136, 7.4653, "Europe/Berlin", (51.4926, 7.4519), {"Signal Iduna Park": (51.4926, 7.4519), "Dortmund Hauptbahnhof": (51.5178, 7.4592)}),
 "Lausanne": (46.5197, 6.6323, "Europe/Zurich", (46.5090, 6.6270), {"Ouchy": (46.5070, 6.6270), "Gare de Lausanne": (46.5168, 6.6291)}),
 "Graz": (47.0707, 15.4395, "Europe/Vienna", (47.0560, 15.4500), {"Schloßberg": (47.0760, 15.4370), "Graz Hauptbahnhof": (47.0724, 15.4164)}),
 "Salzburg": (47.8095, 13.0550, "Europe/Vienna", (47.7950, 13.0040), {"Festung Hohensalzburg": (47.7950, 13.0476), "Salzburg Hauptbahnhof": (47.8130, 13.0457)}),
 "Toulouse": (43.6047, 1.4442, "Europe/Paris", (43.5860, 1.4930), {"Place du Capitole": (43.6044, 1.4434), "Cité de l'espace": (43.5866, 1.4932)}),
 "Bordeaux": (44.8378, -0.5792, "Europe/Paris", (44.8620, -0.5500), {"Place de la Bourse": (44.8414, -0.5700), "Cité du Vin": (44.8625, -0.5502)}),
 "Montpellier": (43.6108, 3.8767, "Europe/Paris", (43.6220, 3.8130), {"Place de la Comédie": (43.6085, 3.8797), "Gare Saint-Roch": (43.6047, 3.8808)}),
 "Strassburg": (48.5734, 7.7521, "Europe/Paris", (48.5970, 7.7700), {"Petite France": (48.5800, 7.7410), "Gare de Strasbourg": (48.5850, 7.7340)}),
 "Gdansk": (54.3520, 18.6466, "Europe/Warsaw", (54.4060, 18.5700), {"Długi Targ": (54.3486, 18.6532), "Gdańsk Główny": (54.3555, 18.6440)}),
 "Wroclaw": (51.1079, 17.0385, "Europe/Warsaw", (51.1070, 17.0780), {"Hala Stulecia": (51.1069, 17.0773), "Wrocław Główny": (51.0980, 17.0365)}),
 "Poznan": (52.4064, 16.9252, "Europe/Warsaw", (52.3980, 16.8580), {"Stary Rynek": (52.4083, 16.9340), "Poznań Główny": (52.4020, 16.9120)}),
 "Lodz": (51.7592, 19.4560, "Europe/Warsaw", (51.7800, 19.4470), {"Manufaktura": (51.7800, 19.4470), "Łódź Fabryczna": (51.7690, 19.4680)}),
 "DenHaag": (52.0705, 4.3007, "Europe/Amsterdam", (52.1100, 4.2800), {"Binnenhof": (52.0796, 4.3130), "Den Haag Centraal": (52.0808, 4.3248)}),
 "Utrecht": (52.0907, 5.1214, "Europe/Amsterdam", (52.0850, 5.1700), {"Domtoren": (52.0907, 5.1213), "Utrecht Centraal": (52.0894, 5.1100)}),
 "Brno": (49.1951, 16.6068, "Europe/Prague", (49.1860, 16.5800), {"Špilberk": (49.1944, 16.5994), "Brno hlavní nádraží": (49.1906, 16.6127)}),
 "Bombay": (19.0760, 72.8777, "Asia/Kolkata", (19.0600, 72.8360), {"Gateway of India": (18.9220, 72.8347), "Chhatrapati Shivaji Terminus": (18.9398, 72.8355)}),
 "CapeTown": (-33.9249, 18.4241, "Africa/Johannesburg", (-33.9080, 18.4170), {"V&A Waterfront": (-33.9036, 18.4205), "Cape Town International Airport": (-33.9700, 18.5970)}),
 "Johannesburg": (-26.2041, 28.0473, "Africa/Johannesburg", (-26.1076, 28.0567), {"Sandton City": (-26.1090, 28.0530), "Apartheid Museum": (-26.2376, 28.0090)}),
 "Auckland": (-36.8485, 174.7633, "Pacific/Auckland", (-36.8630, 174.7770), {"Sky Tower": (-36.8485, 174.7622), "Eden Park": (-36.8750, 174.7448)}),
 "Brisbane": (-27.4698, 153.0251, "Australia/Brisbane", (-27.4850, 153.0350), {"South Bank Parklands": (-27.4790, 153.0220), "Suncorp Stadium": (-27.4648, 153.0095)}),
 "Perth": (-31.9523, 115.8613, "Australia/Perth", (-31.9510, 115.8890), {"Kings Park": (-31.9610, 115.8420), "Optus Stadium": (-31.9510, 115.8890)}),
 "Vancouver": (49.2827, -123.1207, "America/Vancouver", (49.2620, -123.1140), {"Canada Place": (49.2888, -123.1111), "Stanley Park": (49.3017, -123.1417)}),
 "Seattle": (47.6062, -122.3321, "America/Los_Angeles", (47.6530, -122.3060), {"Space Needle": (47.6205, -122.3493), "Pike Place Market": (47.6097, -122.3425)}),
 "Philadelphia": (39.9526, -75.1652, "America/New_York", (39.9680, -75.1790), {"Independence Hall": (39.9489, -75.1500), "30th Street Station": (39.9557, -75.1820)}),
 "Miami": (25.7617, -80.1918, "America/New_York", (25.7930, -80.1390), {"Bayside Marketplace": (25.7785, -80.1868), "Miami International Airport": (25.7959, -80.2870)})
}
FIRST = {"Lyon", "Marseille", "Manchester", "Birmingham", "Edinburgh", "NewYork", "LosAngeles", "Chicago", "SanFrancisco", "Toronto", "Montreal", "Sydney", "Melbourne", "Paris", "Dublin", "Luxemburg", "London", "WashingtonDC", "Ottawa", "Canberra", "Singapore", "Bangkok"}  # number before the street
def sh(*a, env=None, input=None): return subprocess.run([str(x) for x in a], capture_output=True, text=True, input=input, env={**os.environ, **(env or {})})
def far(a, b, c, d): return math.hypot(a - c, (b - d) * math.cos(math.radians(a))) * 111195
def plain(s): return s if any(ord(c) > 0x24f for c in s) else "".join(c for c in unicodedata.normalize("NFD", s) if not unicodedata.combining(c)).replace("ß", "ss").replace("ø", "o").replace("Ø", "O").replace("ł", "l").replace("Ł", "L").replace("æ", "ae")
def get(u): return json.loads(urllib.request.urlopen(urllib.request.Request(u, headers={"User-Agent": "Viaro (https://github.com/oscn2/viaro)"}), timeout=30).read())
def find(pack, la, lo, words):  # [[(name, city, class, km, lat, lon)...] per word]
    o = json.loads(sh(V, "found", pack, f"{la},{lo}", *words).stdout); return o
def check(n, only):
    la, lo, zone, there, places = C[n]; raw, pack = D / f"{n}.osm.pbf", D / f"{n}.viaro"; line = [f"{n:11}"]; out = open(D / f"{n}.txt", "a"); say = lambda *a: print(*a, file=out)
    say("\n#####", n, time.strftime("%H:%M"), only)
    if "import" in only or not pack.exists():
        t = D / f"tmp-{n}"; t.mkdir(exist_ok=True); r = sh(V, "import", raw, pack, t, "6", "paths"); l = r.stdout.splitlines()[-2:]; say(r.stdout[-300:], r.stderr); line.append("import " + (l[1].split()[1] if r.returncode == 0 else "FAILED") + f" {pack.stat().st_size >> 20} MB")
    if "zones" in only: r = sh(V, "zones", pack).stdout; say(r); line.append(f"zones {len(r.splitlines())}")
    if "survey" in only: r = sh(V, "survey", raw, "0"); say(r.stdout)
    if "search" in only:
        a = [l.split("\t")[1:] for l in sh(V, "survey", raw, "60").stdout.splitlines() if l.startswith("A\t")]; words, want = [], []
        for x in a:
            s, h, city = x[2], x[3], x[5]; w = f"{h} {s}" if n in FIRST else f"{s} {h}"
            for q in (f"{w}, {city}" if city else w, plain(f"{w} {city}")): words.append(q); want.append((float(x[0]), float(x[1])))
        k = len(words); words += [q for p in places for q in (p, plain(p))]; want += [v for v in places.values() for _ in (0, 1)]
        ms = 0; good = bad = ok = no = 0
        for i, (q, w, r) in enumerate(zip(words, want, find(pack, la, lo, words))):
            ms = max(ms, r["ms"]); l = r["l"]; d = far(*w, l[0]["la"], l[0]["lo"]) if l else 9e9; any5 = min((far(*w, x["la"], x["lo"]) for x in l[:5]), default=9e9); fine = d < (250 if i < k else 1200)
            if i < k: good += fine; bad += not fine
            else: ok += fine; no += not fine
            if not fine: say(f"  search {q!r}: first {l[0]['n'] + ', ' + l[0]['c'] + ' ' + l[0]['k'] if l else '-'} {d/1000:.1f} km off, best of five {any5/1000:.1f}")
        line.append(f"addresses {good}/{good+bad} places {ok}/{ok+no} max {ms:.0f} ms")
    if "hours" in only:
        t = int(sh("date", "-d", "2027-01-12 08:30", "+%s", env={"TZ": zone}).stdout); r = sh(V, "hours", pack, "120", t, env={"TZ": zone, "VIARO_NEAR": f"{la},{lo}"}).stdout.splitlines(); say("\n".join(r)); line.append("hours " + (r[-1].split("closed roads ")[1].split(";")[0] if len(r) > 1 else "FAILED") + f" ({r[0].split()[0] if r else '-'} roads)")
    if "routes" in only: r = sh(sys.executable, R / "tools/route_check.py", pack, "--near", f"{la},{lo}", "--count", "12", "--seed", "5"); say(r.stdout, r.stderr[-500:]); line.append((r.stdout.splitlines() or ["routes FAILED"])[-1].replace("median time ours/", ""))
    if "transit" in only:
        try:
            i = get(f"https://api.transitous.org/api/v5/plan?fromPlace={la},{lo}&toPlace={there[0]},{there[1]}&time={time.strftime('%Y-%m-%dT10:00:00Z')}&numItineraries=4")["itineraries"]; names = set()
            for x in i:
                l = [(q["mode"], q.get("displayName") or q.get("routeShortName") or "", q.get("agencyName", ""), q.get("routeColor", ""), q.get("headsign", ""), q["from"].get("track")) for q in x["legs"] if q["mode"] != "WALK"]; say("  transit", x["duration"] // 60, "min", l); names |= {f"{q[0][:4]}:{q[1]}" for q in l}
            line.append(f"transit {len(i)} [{', '.join(sorted(names))}]")
        except Exception as e: line.append("transit " + repr(e)[:60])
    out.close(); print(" | ".join(line), flush=True)
p = argparse.ArgumentParser(); p.add_argument("city", nargs="+"); p.add_argument("--only", default="import,survey,zones,search,hours,routes,transit"); o = p.parse_args()
for n in o.city:
    try: check(n, o.only.split(","))
    except Exception as e: print(n, "ERROR", repr(e)[:300], flush=True)
