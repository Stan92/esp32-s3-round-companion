🇫🇷 **Français** · 🇬🇧 [English](README.en.md)

# Rond : un compagnon de bureau sur un écran rond

Une petite montre de bureau connectée, sur une carte **ESP32-S3** à écran tactile rond : six cadrans, la météo, la radio par Internet, trois réveils et un jeu qui se joue en penchant la carte. Elle se pilote du doigt ou depuis un téléphone, sans application à installer.

<p align="center"><img src="images/carte.jpg" width="420" alt="La carte en fonctionnement, avec le cadran Chronographe"></p>

La carte en une minute (les écrans ont été relevés sur la carte ; la musique a été composée pour la vidéo) :

<div align="center">

https://github.com/user-attachments/assets/9994a165-9053-4fcd-9427-39ceb1d60253

</div>

Le programme est écrit en C++ avec ESP-IDF et LVGL, et entièrement commenté en français.

<table>
<tr>
<td align="center"><img src="images/cadran-aurore.png" width="200" alt="Cadran Aurore"><br>Aurore</td>
<td align="center"><img src="images/cadran-orbites.png" width="200" alt="Cadran Orbites"><br>Orbites</td>
<td align="center"><img src="images/cadran-atelier.png" width="200" alt="Cadran Atelier"><br>Atelier</td>
</tr>
<tr>
<td align="center"><img src="images/cadran-chronographe.png" width="200" alt="Cadran Chronographe"><br>Chronographe</td>
<td align="center"><img src="images/cadran-lune.png" width="200" alt="Cadran Lune"><br>Lune</td>
<td align="center"><img src="images/cadran-lume.png" width="200" alt="Cadran Lume"><br>Lume</td>
</tr>
</table>

## Ce que fait la carte

| Menu | Ce qui se passe |
|---|---|
| Montre | Six cadrans ; on passe de l'un à l'autre en glissant le doigt. Le cadran choisi est retenu. Une cloche signale qu'un réveil est armé |
| Météo | Le temps qu'il fait, dans une scène animée (soleil, nuages, pluie, neige, orage, brouillard, de jour ou de nuit), et les deux jours suivants |
| Réveil | Trois réveils, réglés en tournant le doigt sur le bord de l'écran. À l'heure dite, un soleil se lève pendant que le son monte doucement : la radio, ou le début du *Clair de lune* de Debussy |
| Radio | Jusqu'à douze stations, deux habillages (Anneau et Onde néon) dont les barres suivent le son |
| Réglages | Page web, luminosité, veille de l'écran, Wi-Fi |
| Jeu | Un labyrinthe à bille en cinq niveaux : on penche la carte pour faire rouler la bille jusqu'au centre |

<table>
<tr>
<td align="center"><img src="images/menu.png" width="200" alt="Le menu"><br>Le menu</td>
<td align="center"><img src="images/meteo.png" width="200" alt="La météo"><br>La météo</td>
<td align="center"><img src="images/jeu.png" width="200" alt="Le labyrinthe à bille"><br>Le labyrinthe à bille</td>
</tr>
<tr>
<td align="center"><img src="images/radio-anneau.png" width="200" alt="La radio, habillage Anneau"><br>La radio, Anneau</td>
<td align="center"><img src="images/radio-onde.png" width="200" alt="La radio, habillage Onde néon"><br>La radio, Onde néon</td>
<td align="center"><img src="images/reveil.png" width="200" alt="Un réveil"><br>Un réveil</td>
</tr>
<tr>
<td align="center"><img src="images/reveil-couronne.png" width="200" alt="L'heure se règle en tournant"><br>L'heure se règle en tournant</td>
<td align="center"><img src="images/reveil-aube.png" width="200" alt="Le réveil sonne"><br>Le réveil sonne</td>
<td align="center"><img src="images/wifi-qr.png" width="200" alt="Premier démarrage"><br>Premier démarrage</td>
</tr>
</table>

Les écrans ci-dessus ont été relevés sur la carte, avec une heure et une météo choisies pour l'occasion.

### Les gestes

- **Glisser à gauche ou à droite** : cadran, entrée du menu, réveil, réglage ou habillage de la radio suivant.
- **Deux appuis rapprochés** : ouvrir le menu depuis un cadran, y revenir depuis un autre écran.
- **Toucher le grand médaillon du menu** : ouvrir l'entrée.
- **Maintenir le bouton BOOT trois secondes** : oublier le réseau Wi-Fi.
- **Sur batterie, maintenir le bouton PWR** : jusqu'à l'affichage de « Démarrage » pour allumer la carte, deux secondes pour l'éteindre. Le niveau de la batterie se lit dans Réglages (premier écran). Éteinte, elle ne fait plus sonner les réveils. Câble USB branché, l'extinction marche aussi : l'écran devient noir, la batterie continue de se charger, et un appui sur PWR rallume la carte. Brancher le câble sur une carte éteinte l'allume. Pour installer un programme, la carte doit être allumée : éteinte, son port série disparaît.

### La veille de l'écran

L'écran s'éteint après cinq minutes sans activité (réglable de 1 à 30 minutes, ou jamais). Il se rallume quand on le touche, quand on prend la carte en main ou quand un réveil sonne. La radio et les réveils continuent pendant ce temps.

## Depuis le téléphone

La carte sert une page web à tout appareil du même réseau. Réglages → Page web affiche un code QR qui l'ouvre ; elle répond aussi à son nom, `http://rond-xxxx.local/`, que l'on peut changer.

<table>
<tr>
<td align="center"><img src="images/page-telecommande.png" width="240" alt="La télécommande"><br>La télécommande</td>
<td align="center"><img src="images/page-wifi.png" width="240" alt="Le choix du Wi-Fi, au premier démarrage"><br>Le choix du Wi-Fi, au premier démarrage</td>
</tr>
</table>

- **Télécommande** : choisir ce que la carte affiche, la station, le volume, l'habillage.
- **Réveils** : l'heure à la minute près, les jours, le son.
- **Stations** : chercher des radios par nom ou par genre, les ajouter, les ranger.
- **Réglages** : luminosité, veille, nom de la carte, réseau, redémarrage.

La page n'a pas de mot de passe : tout appareil du réseau peut piloter la carte.

## Matériel

**Waveshare ESP32-S3-Touch-LCD-1.85** ([Amazon](https://www.amazon.fr/dp/B0DK9FZ72X)). Le nom complet de l'annonce : « Waveshare ESP32-S3 Carte de développement avec écran tactile rond de 4,7 cm, 360 × 360 pixels, écran LCD couleur 262 K avec ESP32-S3, prend en charge WiFi et Bluetooth, processeur double cœur LX7 32 bits ».

| | |
|---|---|
| Processeur | ESP32-S3R8, deux cœurs LX7 à 240 MHz, Wi-Fi 2,4 GHz, Bluetooth LE |
| Mémoire | 16 Mo de flash, 8 Mo de PSRAM |
| Écran | rond, 1,85 pouce (4,7 cm), 360 × 360 points, puce ST77916 |
| Tactile | CST816 |
| Son | convertisseur PCM5101, haut-parleur sur le connecteur SPK |
| Mouvement | QMI8658, utilisé par le jeu et par le réveil de l'écran |
| Horloge | PCF85063, qui garde l'heure |
| Non utilisés | microphone, lecteur microSD, Bluetooth |

<p align="center"><img src="images/carte-waveshare.jpg" width="420" alt="La carte Waveshare : dimensions, connecteurs et boutons"><br>Dimensions en millimètres, connecteurs et boutons (illustration du fabricant, Waveshare)</p>

Rien à souder ni à brancher : un câble USB-C suffit. Waveshare a monté deux dalles différentes selon les séries ; le programme reconnaît la sienne au démarrage.

## Compiler et flasher

1. Installer [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/get-started/) (projet développé avec la version 6.1.1).
2. Brancher la carte en USB-C et relever son port (`COM7`, `/dev/ttyACM0`…).
3. Depuis la racine du dépôt :

```
idf.py build
idf.py -p <PORT> flash monitor
```

**Version du programme** : `PROJECT_VER` dans le `CMakeLists.txt` du projet (`1.2.0`). Elle s'affiche au démarrage (`App version`) et, si la carte est reliée à Kiwibi, sur sa fiche avec la version du composant kiwibi. L'augmenter à chaque version publiée : le dernier nombre pour une correction, celui du milieu pour une nouveauté.

**Kiwibi** : Si la carte n'arrive pas à joindre Kiwibi, sa page dit pourquoi sous « Code enregistré, liaison en cours… » (réseau introuvable, mot de passe Wi-Fi refusé, clé refusée…), et Kiwibi l'apprend à la liaison suivante.

Les composants externes sont téléchargés à la première compilation, qui prend quelques minutes. `Ctrl+]` quitte le moniteur.

Après une modification de `sdkconfig.defaults`, supprimer `sdkconfig` avant de recompiler.

### Premier démarrage

Sans réseau connu, la carte crée son propre Wi-Fi et affiche un code QR. Le téléphone qui le scanne rejoint ce réseau et ouvre une page : on y choisit le Wi-Fi de la maison et on tape son mot de passe. La carte s'y connecte, ferme son réseau, et retient le choix.

### Sans Wi-Fi

La montre, les réveils (avec la mélodie) et le jeu fonctionnent sans réseau ; la météo, la radio et la page web attendent son retour.

- **Le réseau connu ne répond pas** (box éteinte, carte emportée ailleurs) : la carte montre l'heure et le réessaie chaque minute.
- **Aucun réseau à lui donner** : sur la page du téléphone, choisir « Utiliser la carte sans Wi-Fi ». Le téléphone lui donne l'heure. Si elle la connaît déjà, deux appuis sur le code QR suffisent.
- **Lui donner un réseau plus tard** : Réglages → Autre réseau.

### Si le programme ne tient plus

Les cadrans et le menu sont des images rangées dans le programme : il pèse environ 4,5 Mo, dans une partition de 8 Mo. À la fin de chaque compilation, `idf.py` écrit la place qui reste :

```
rond.bin binary size 0x... bytes. Smallest app partition is 0x800000 bytes. 0x... bytes (..%) free.
```

Si la compilation échoue avec « app partition is too small », augmenter la taille de la ligne `factory` dans `partitions.csv` :

```
factory,    app,  factory,  0x10000,  12M
```

La flash fait 16 Mo et `factory` commence à 64 Ko : la partition peut aller jusqu'à presque 16 Mo. Recompiler et flasher suffit ; le réseau Wi-Fi et les réglages, rangés dans une autre partition, sont conservés.

## Organisation du dépôt

| Dossier | Contenu |
|---|---|
| `main` | le programme principal : démarrage, navigation entre les écrans |
| `components/board` | l'écran, le tactile, le capteur de mouvement, le câblage |
| `components/ui` | les écrans : cadrans, menu, météo, radio, réveil, jeu |
| `components/audio` | le haut-parleur, la radio, la mélodie du réveil |
| `components/alarm` | les trois réveils |
| `components/timekeeping` | l'heure, par Internet et par la puce d'horloge |
| `components/weather` | la position et la météo |
| `components/wifi`, `components/web` | la connexion, le serveur et les pages web |

## Tests

Les calculs qui ne touchent pas au matériel sont essayés sur PC, sans la carte : règles des réveils, appui long sur un bouton, liste des stations, lecture des réponses météo, format de la puce d'horloge, textes des pages web, réponses du portail Wi-Fi. Il faut seulement `g++` (Linux, macOS, ou WSL sous Windows) :

```
bash host_test/run.sh
```

Chaque composant concerné a un dossier `host_test`. Ces dossiers n'entrent pas dans le programme de la carte. L'écran, le son et le Wi-Fi s'essaient sur la carte.

## Limites

- Le Wi-Fi fonctionne en 2,4 GHz seulement.
- Débranchée, la carte oublie l'heure, sauf avec une pile sur son connecteur RTC. Sans Wi-Fi au redémarrage, elle la redemande au téléphone par son code QR.
- La météo se base sur la position déduite de l'adresse Internet, qui peut désigner une ville voisine.
- Le Bluetooth de l'ESP32-S3 ne transporte pas la musique : pas de casque ni d'enceinte sans fil.

## Services utilisés

La carte demande sa position approximative à [ipwho.is](https://ipwho.is/) (à défaut [geojs.io](https://www.geojs.io/)), puis la météo à [Open-Meteo](https://open-meteo.com/). La recherche de stations, faite par le téléphone, passe par [Radio Browser](https://www.radio-browser.info/).

## Licence

Le code de ce dépôt est sous licence MIT (fichier `LICENSE`). Les polices Inter intégrées au firmware gardent leur propre licence, la SIL Open Font License 1.1.

## Remerciements

- Police [Inter](https://rsms.me/inter/) de Rasmus Andersson (SIL Open Font License 1.1).
- [LVGL](https://lvgl.io/) pour l'affichage, et les composants d'Espressif.
- L'[exemple de Waveshare](https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.85) pour le câblage et les réglages de la dalle.
- *Clair de lune* de Claude Debussy, d'après la partition du domaine public de [Mutopia](https://www.mutopiaproject.org/).

## 🍹 Offrez-moi une Caipi

Ce projet est libre et gratuit, mais les Caipirinhas ne le sont pas !

Si vous appréciez mon travail ou si ce projet vous est utile, n'hésitez pas à m'offrir une Caipi pour soutenir son développement.

[![Offrez-moi une Caipi](https://img.shields.io/badge/🍹_Offrez--moi_une_Caipi-A3E635?style=for-the-badge)](https://ko-fi.com/stan92200)

Merci pour votre soutien et à votre santé ! 💚
