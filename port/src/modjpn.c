/**
 * MOD: japanese text - the port's own menu text in Japanese, in the PAL ROM's
 * French, German, Italian and Spanish, and in UK spelling (modlang.c).
 *
 * The port's menus (Extended, the Combat Simulator's added options, the
 * physics, gravity and mods menus...) have their text written in English.
 * While the game's text is Japanese (g_Jpn: the JPN version, or the JPN ROM's
 * Japanese) or one of the PAL languages, the text functions (textRender,
 * textRenderProjected, textMeasure and textWrap) pass each text through
 * modjpnText, which gives the text in that language from the table here (a
 * shorter one while more than one player's menu is on screen, where it has
 * one: g_ModJpnShorts), or in English (UK) the text in UK spelling
 * (modjpnUkSpelling). The wording follows the
 * game's own text in that language where it has the same thing ("Back" is
 * 戻る, Retour, Zurück, Esci, Volver; a simulant シミュラント, Simulant,
 * replicante, Simulante...). French is France's and Spanish Spain's, as the
 * PAL version's (Vídeo, Ratón, Mando).
 *
 * The texts are UTF-8 here and turned into the game's text encoding the first
 * time they're needed: Japanese two bytes a character (both with the top bit
 * set; ASCII stays one byte), with the table in modjpn_chars.c, and the PAL
 * languages' accented letters one byte each (Latin-1, the ones the PAL fonts
 * have). A character the font doesn't have leaves that text in English
 * (logged once).
 *
 * A text is found by the whole text, without a newline at its end (kept as it
 * is). In a text with numbers or names, %d stands for a number and %s for any
 * text: in the translation, %d puts the number back as it was, %D in
 * full-width digits (as the Japanese game writes them: プレイヤー１) and %s
 * the text.
 *
 * Names a player can type (simulants, teams, presets) go through it too, so
 * texts that could be one ("Dark", the colors, which the game's Japanese
 * keeps in English as team names) aren't listed.
 */
#include <stdlib.h>
#include <string.h>
#include <PR/ultratypes.h>
#include "types.h"
#include "data.h"
#include "system.h"
#include "modjpn.h"
#include "modlang.h"

// The languages: Japanese, then the PAL version's (MODLANG_FR... - 1 + 1)
#define MODJPN_JP 0
#define MODJPN_NUMLANGS 5

struct modjpntext {
	const char *en;
	const char *tr[MODJPN_NUMLANGS];         // UTF-8: Japanese, French, German, Italian, Spanish
	char *encoded[MODJPN_NUMLANGS];          // the game's encoding (no newline at the end), once needed
	bool failed[MODJPN_NUMLANGS];            // a character the game's font doesn't have
};

static struct modjpntext g_ModJpnTexts[] = {
	// The game's own wording
	{ "Back", { "戻る", "Retour", "Zurück", "Esci", "Volver" } },
	{ "Off", { "オフ", "Non", "Aus", "No", "No" } },
	{ "On", { "オン", "Oui", "Ein", "Sì", "Sí" } },
	{ "Both", { "両方", "Les deux", "Beide", "Entrambi", "Ambos" } },
	{ "All", { "全て", "Tout", "Alle", "Tutti", "Todos" } },
	{ "None", { "無し", "Aucun", "Keine", "Nessuno", "Ninguno" } },
	{ "NONE", { "無し", "AUCUN", "KEINE", "NESSUNO", "NINGUNO" } },
	{ "Random", { "ランダム", "Hasard", "Zufällig", "A caso", "Aleatorio" } },
	{ "Custom", { "カスタム", "Perso.", "Individuell", "Personale", "Personalizado" } },
	{ "Default", { "標準", "Par défaut", "Standard", "Predefinito", "Por Defecto" } },
	{ "Def.", { "標準", "Défaut", "Std.", "Pred.", "Def." } },
	{ "Auto", { "オート", "Auto", "Auto", "Auto", "Auto" } },
	{ "Character", { "キャラクター", "Personnage", "Charakter", "Personaggio", "Personaje" } },
	{ "Hold", { "ホールド", "Fixe", "Halten", "Tieni premuto", "Mantener" } },
	{ "Toggle", { "切り替え", "Alt.", "Umschalten", "Attiva/Disattiva", "Cambiar" } },
	{ "Wide", { "ワイド", "Large", "Breitbild", "Allargato", "Panorámica" } },
	{ "Select All", { "全て選択", "Choisir: tout", "Alle", "Seleziona tutto", "Seleccionar Todo" } },
	{ "Select None", { "選択しない", "Choisir: rien", "Keine", "Nessuna selezione", "Deseleccionar Todo" } },
	{ "Combat Simulator", { "コンバットシミュレータ", "Simulateur de Combat", "Kampfsimulator", "Simulatore lotta", "Simulador de Combate" } },
	{ "Classic Weapons", { "クラシックウェポン", "Armes classiques", "Klassische Waffen", "Armi classiche", "Armas Clásicas" } },
	{ "Player %d", { "プレイヤー%D", "Joueur %d", "Spieler %d", "Giocat. %d", "Jugador %d" } },
	{ "%d:", { "%D：", "%d:", "%d:", "%d:", "%d:" } },
	{ "%d.%d s", { "%d.%d秒", "%d.%d s", "%d.%d s", "%d.%d s", "%d.%d s" } }, // seconds (the physics sliders) // a simulant's slot number past 8 (the game's 1-8: １：)

	// Simulant types (the game's, as in Change Type...)
	{ "Peace", { "平和タイプ", "Peace-Sim", "PazifistSim", "RepPace", "SimPaz" } },
	{ "Shield", { "防御タイプ", "Armu-Sim", "SchildSim", "RepScudo", "SimEscudo" } },
	{ "Rocket", { "爆発タイプ", "Roket-Sim", "RaketenSim", "RepMissile", "SimCohete" } },
	{ "Kaze", { "神風タイプ", "Kaze-Sim", "SuizidSim", "RepKaze", "SimKamika" } },
	{ "Fist", { "素手タイプ", "Poing-Sim", "FaustSim", "RepPugno", "SimLucha" } },
	{ "Prey", { "悪役タイプ", "Proie-Sim", "JägerSim", "RepPreda", "SimPresa" } },
	{ "Coward", { "軟弱タイプ", "Lâche-Sim", "FeiglingSim", "RepCodar", "SimCobard" } },
	{ "Judge", { "正統タイプ", "Juge-Sim", "JustizSim", "RegGiusto", "SimJuez" } },
	{ "Feud", { "執念タイプ", "Fixe-Sim", "VendetSim", "RepLite", "SimPelea" } },
	{ "Speed", { "高速タイプ", "Speed-Sim", "SpeedSim", "RepAgile", "SimVeloz" } },
	{ "Turtle", { "低速タイプ", "Tortue-Sim", "TurtleSim", "RepTarta", "SimTortug" } },
	{ "Venge", { "反撃タイプ", "Venge-Sim", "RacheSim", "RepVendi", "SimVengan" } },

	// GoldenEye X's weapons and ammo (the mod's English names; the game's own names where it has the same)
	{ "Hunting Knife", { "ハンティングナイフ", "Couteau de chasse", "Jagdmesser", "Coltello da caccia", "Cuchillo de Caza" } },
	{ "Knife", { "ナイフ", "Couteau", "Messer", "Pugnale", "Cuchillo" } },
	{ "PP7 (silenced)", { "PP7（サイレンサー）", "PP7 (silencieux)", "PP7 (Schalld.)", "PP7 (silenziata)", "PP7 (silenc.)" } },
	{ "D5K (silenced)", { "D5K（サイレンサー）", "D5K (silencieux)", "D5K (Schalld.)", "D5K (silenziato)", "D5K (silenc.)" } },
	{ "Shotgun", { "ショットガン", "Fusil pompe", "Schrotflinte", "Fucile a pompa", "Escopeta" } },
	{ "Automatic Shotgun", { "オートショットガン", "Fusil pompe auto", "Automatik-Schrotflinte", "Fucile a pompa autom.", "Escopeta Automática" } },
	{ "Auto Shotgun", { "オートショットガン", "Fusil pompe auto", "Auto-Schrotflinte", "Fucile autom.", "Escopeta Auto." } },
	{ "Sniper Rifle", { "Ｓライフル", "Fusil sniper", "Sniper-Gewehr", "Fucile cecchino", "Rifle de Francotirador" } },
	{ "Cougar Magnum", { "クーガーマグナム", "Magnum Cougar", "Cougar Magnum", "Magnum Cougar", "Magnum Cougar" } },
	{ "Golden Gun", { "ゴールデンガン", "Pistolet d'or", "Goldene Pistole", "Pistola d'oro", "Pistola de Oro" } },
	{ "Silver PP7", { "シルバーPP7", "PP7 d'argent", "Silberne PP7", "PP7 d'argento", "PP7 de Plata" } },
	{ "Gold PP7", { "ゴールドPP7", "PP7 en or", "Goldene PP7", "PP7 d'oro", "PP7 de Oro" } },
	{ "Moonraker Laser", { "ムーンレイカー・レーザー", "Laser Moonraker", "Moonraker-Laser", "Laser Moonraker", "Láser Moonraker" } },
	{ "Watch Laser", { "ウォッチレーザー", "Montre laser", "Laseruhr", "Orologio laser", "Reloj Láser" } },
	{ "Grenade Launcher", { "Ｇランチャ", "Lance-grenades", "Granat-Werfer", "Lanciagranate", "Lanzagranadas" } },
	{ "G-Launcher", { "Ｇランチャ", "Lance-gren.", "G-Werfer", "Lanciagr.", "Lanzagran." } },
	{ "Rocket Launcher", { "Ｒランチャ", "L-roquettes", "Raketenwerfer", "Lanciamissili", "Lanzacohetes" } },
	{ "R-Launcher", { "Ｒランチャ", "L-roquettes", "R-Werfer", "Lanciam.", "Lanzacoh." } },
	{ "Grenade", { "手りゅう弾", "Grenade", "Granate", "Granata", "Granada" } },
	{ "Timed Mine", { "時限爆弾", "Mine retard.", "Zeitzünder-Mine", "Mina orologeria", "Mina Tiempo" } },
	{ "Proximity Mine", { "センサー爆弾", "Mine prox.", "Annäherungs-Mine", "Mina prossimità", "Mina de Proximidad" } },
	{ "Proxy Mine", { "センサー爆弾", "Mine prox.", "A-Mine", "Mina pross.", "Mina Prox." } },
	{ "Remote Mine", { "リモート爆弾", "Mine télécom.", "Fernzünder-Mine", "Mina distanza", "Mina Remota" } },
	{ "Taser", { "テイザー", "Taser", "Taser", "Taser", "Táser" } },
	{ "Platinum Gun", { "プラチナガン", "Pistolet de platine", "Platin-Pistole", "Pistola di platino", "Pistola de Platino" } },
	{ "AR33 Assault Rifle", { "AR33アサルトライフル", "Fusil d'assaut AR33", "AR33 Sturmgewehr", "Fucile d'assalto AR33", "Fusil de Asalto AR33" } },
	{ "hunting knife", { "ハンティングナイフ", "Couteau de chasse", "Jagdmesser", "coltello da caccia", "cuchillo de caza" } },
	{ "hunting knives", { "ハンティングナイフ", "Couteaux de chasse", "Jagdmesser", "coltelli da caccia", "cuchillos de caza" } },
	{ "golden bullet", { "黄金の弾", "Balle en or", "Goldene Kugel", "pallottola d'oro", "bala dorada" } },
	{ "golden bullets", { "黄金の弾", "Balles en or", "Goldkugeln", "pallottole d'oro", "balas doradas" } },
	{ "battery packs", { "バッテリー", "Piles", "Batterien", "batterie", "baterías" } },

	// GoldenEye X's weapon functions (the mod's English; the game's own wording where it has the same)
	{ "Single Shot", { "シングルショット", "Tir simple", "Einzelfeuer", "Colpo singolo", "Disparo único" } },
	{ "Rapid Fire", { "連射", "Tir rapide", "Schnellfeuer", "Fuoco rapido", "Fuego rápido" } },
	{ "Burst Fire", { "高速連射", "Tir explosif", "Feuerstoß", "Fuoco a raffica", "Fuego en ráfaga" } },
	{ "3-Round Burst", { "３連射", "Tir 3 balles", "dreifacher Schuss", "Triplice esplosione", "Ráfaga 3 Cartuchos" } },
	{ "Shotgun Fire", { "シングルショット", "Tir simple", "Schrotflintenfeuer", "Fuoco a scoppio", "Fuego de escopeta" } },
	{ "Explosive Shells", { "爆弾シェル", "Balles explosives", "Explosiv-Munition", "Capsule esplosive", "Cartuchos Explosivos" } },
	{ "Pistol Whip", { "グリップアタック", "Coup de crosse", "Schlag", "Botta col calcio", "Culatazo" } },
	{ "Use Scope", { "常時スコープ", "Utiliser Scope", "Zielfernrohr kompatibel", "Usa cannocchiale", "Usar Mirilla" } },
	{ "Crouch", { "しゃがみ", "S'accroupir", "Hocken", "Accucciarsi", "Agacharse" } },
	{ "Pulse Fire", { "レーザーパルス", "Impulsion", "Feuerstöße", "Fuoco a impulsi", "Disparo con Ritmo" } },
	{ "Short Range Stream", { "ショートレンジ", "Courte portée", "Kurzstrecken-Strahl", "Laser a breve raggio", "Rayo Bajo-Alcance" } },
	{ "4-Second Fuse", { "４秒ヒューズ", "Fusible 4 secs", "Vier-Sekunden-Zündung", "Miccia a 4 secondi", "Fusible 4 segundos" } },
	{ "Timed Explosive", { "時限爆弾", "Explosif retard.", "verzögerte Explosion", "Esplosivo a orol.", "Explosivo de Tiempo" } },
	{ "Proximity Explosive", { "センサー爆弾", "Explosif prox.", "Expl. bei Näherung", "Esplosivo di pross.", "Explosivo de Proximidad" } },
	{ "Remote Explosive", { "リモート爆弾", "Explosif télécom.", "ferngez. Explosion", "Esplosivo a distanza", "Explosivo Remoto" } },
	{ "Detonate", { "起爆", "Détonation", "Detonator", "Detonazione", "Detonación" } },
	{ "Slash", { "スラッシュ", "Coup de couteau", "Messerstich", "Pugnalata", "Cuchillada" } },
	{ "Throw", { "手投げ", "Lancer", "Werfen", "Lancia", "Lanzar" } },
	{ "Stun", { "スタン", "Étourdir", "Betäuben", "Stordisci", "Aturdir" } },
	{ "Launch Grenade", { "Ｇランチャの弾", "Lancer grenade", "Granate abfeuern", "Lancia granata", "Lanzar Granada" } },
	{ "Launch Rocket", { "ロケット弾", "Lancer roquette", "Raketenabschuss", "Lancio missili", "Lanzar Cohete" } },

	// The Language menu (Japanese: the JPN version has no language names; the others' come from the PAL ROM)
	{ "Japanese", { "にほんご", "Japonais", "Japanisch", "Giapponese", "Japonés" } },
	{ "Language", { "ことば", "Langue", "Sprache", "Lingua", "Idioma" } },
	{ "English", { "えいご", "Anglais", "Englisch", "Inglese", "Inglés" } },
	{ "English (US)", { "えいご（US）", "Anglais (US)", "Englisch (US)", "Inglese (US)", "Inglés (US)" } },
	{ "English (UK)", { "えいご（UK）", "Anglais (UK)", "Englisch (UK)", "Inglese (UK)", "Inglés (UK)" } },
	{ "French", { "フランスご", "Français", "Französisch", "Francese", "Francés" } },
	{ "German", { "ドイツご", "Allemand", "Deutsch", "Tedesco", "Alemán" } },
	{ "Italian", { "イタリアご", "Italien", "Italienisch", "Italiano", "Italiano" } },
	{ "Spanish", { "スペインご", "Espagnol", "Spanisch", "Spagnolo", "Español" } },

	// Combat Simulator: More Options and Items
	{ "More Options", { "その他のオプション", "Autres options", "Weitere Optionen", "Altre opzioni", "Más Opciones" } },
	{ "Start Armed", { "武器を持って開始", "Départ armé", "Bewaffnet starten", "Inizia armato", "Empezar Armado" } },
	{ "Start Shielded", { "シールド装備で開始", "Départ avec bouclier", "Mit Schild starten", "Inizia con scudo", "Empezar con Escudo" } },
	{ "No Disarm", { "武装解除なし", "Pas de désarmement", "Kein Entwaffnen", "Niente disarmo", "Sin Desarme" } },
	{ "Keyboard and Mouse", { "キーボードとマウス", "Clavier et souris", "Tastatur und Maus", "Tastiera e mouse", "Teclado y Ratón" } },
	{ "Sensitivity", { "感度", "Sensibilité", "Empfindlichkeit", "Sensibilità", "Sensibilidad" } },
	{ "Device", { "デバイス", "Appareil", "Gerät", "Dispositivo", "Dispositivo" } },
	{ "Press a button on the controller", { "コントローラーのボタンを押してください", "Appuyez sur un bouton de la manette", "Drücke eine Taste am Controller", "Premi un tasto sul controller", "Pulsa un botón del mando" } },
	{ "or a key for the keyboard and mouse", { "キーボードとマウスはキーを押す", "ou une touche pour clavier et souris", "oder eine Taste für Tastatur und Maus", "o un tasto per tastiera e mouse", "o una tecla para teclado y ratón" } },
	{ "Match Tunes", { "試合の曲", "Musiques du match", "Musik des Matches", "Brani della partita", "Música de la Partida" } },
	{ "Auto Lifts", { "自動エレベーター", "Ascenseurs auto", "Aufzüge automatisch", "Ascensori automatici", "Ascensores Automáticos" } },
	{ "No Drug Blur", { "鎮静剤のぼかし無効", "Sans flou sédatif", "Keine Betäubungsunschärfe", "No sfocatura sedativo", "Sin Visión Borrosa" } },
	{ "No Player on Radar", { "人のレーダー表示無効", "Joueurs hors radar", "Spieler nicht auf Radar", "Giocatori non sul radar", "Jugadores Fuera del Radar" } },
	{ "Sound Limiter", { "サウンドリミッター", "Limiteur de sons", "Sound-Begrenzer", "Limitatore suoni", "Limitador de sonidos" } },
	{ "XBLA Voices", { "XBLA版のボイス", "Voix XBLA", "XBLA-Stimmen", "Voci XBLA", "Voces XBLA" } },
	{ "Auto-Respawn", { "オートリスポーン", "Réapparition auto", "Auto-Respawn", "Rinascita automatica", "Reaparición Automática" } },
	{ "No Doors", { "ドア無し", "Sans portes", "Keine Türen", "Niente porte", "Sin Puertas" } },
	{ "Explosive Sims", { "シミュラント爆発", "Simulants explosifs", "Explosive Simulanten", "Replicanti esplosivi", "Simulantes Explosivos" } },
	{ "Classic Melee", { "クラシック格闘", "Corps à corps classique", "Klassischer Nahkampf", "Lotta classica", "Puños Clásicos" } },
	{ "GoldenEye", { "ゴールデンアイ", "GoldenEye", "GoldenEye", "GoldenEye", "GoldenEye" } },
	{ "GoldenEye Bonus", { "ゴールデンアイ ボーナス", "GoldenEye Bonus", "GoldenEye Bonus", "GoldenEye Bonus", "GoldenEye Bonus" } },
	{ "Random GoldenEye", { "ランダム（ゴールデンアイ）", "GoldenEye au hasard", "Zufällig GoldenEye", "GoldenEye a caso", "GoldenEye Aleatorio" } },
	{ "Items...", { "アイテム", "Objets...", "Items...", "Strumenti...", "Objetos..." } },
	{ "Items", { "アイテム", "Objets", "Items", "Strumenti", "Objetos" } },
	{ "Physics...", { "物理", "Physique...", "Physik...", "Fisica...", "Física..." } },
	{ "Item Respawn Time", { "アイテム再出現時間", "Réapparition des objets", "Item-Wiederkehr", "Ricomparsa strumenti", "Reaparición de Objetos" } },
	{ "Power-Up Respawn Time", { "パワーアップ再出現時間", "Réapparition des bonus", "Power-up-Wiederkehr", "Ricomparsa potenziamenti", "Reaparición de Potenciadores" } },
	{ "Persistent Spawns", { "個別に再出現", "Objets pour chacun", "Items für jeden", "Strumenti per tutti", "Objetos persistentes" } },
	{ "Respawn Sound", { "再出現の効果音", "Son de réapparition", "Wiederkehr-Sound", "Suono ricomparsa", "Sonido de Reaparición" } },
	{ "Instant", { "すぐに", "Immédiat", "Sofort", "Subito", "Inmediato" } },
	{ "Fast", { "高速", "Rapide", "Schnell", "Veloce", "Rápido" } },
	{ "Turbo", { "ターボ", "Turbo", "Turbo", "Turbo", "Turbo" } },
	{ "Lives", { "ライフ", "Vies", "Leben", "Vite", "Vidas" } },
	{ "Lives Mode", { "ライフモード", "Mode vies", "Leben-Modus", "Modalità vite", "Modo Vidas" } },
	{ "Last Standing Wins", { "最後の一人が勝ち", "Dernier debout gagne", "Letzter gewinnt", "Ultimo in piedi vince", "Gana el Último en Pie" } },
	{ "Lives %d", { "ライフ %d", "Vies %d", "Leben %d", "Vite %d", "Vidas %d" } },
	{ "Team Lives %d", { "チームライフ %d", "Vies équipe %d", "Team-Leben %d", "Vite squadra %d", "Vidas Equipo %d" } },
	{ "Out", { "脱落", "Eliminé", "Raus", "Eliminato", "Eliminado" } },
	{ "Solo", { "個人", "Solo", "Solo", "Singolo", "Individual" } },
	{ "Team", { "チーム", "Equipe", "Team", "Squadra", "Equipo" } },
	{ "Kill Feed", { "キルログ", "Liste des frags", "Abschussliste", "Elenco uccisioni", "Lista de Bajas" } },
	{ "Time Remaining", { "残り時間", "Temps restant", "Restzeit", "Tempo rimasto", "Tiempo Restante" } },
	{ "Name Banner...", { "ネームバナー", "Bannière de nom...", "Namensbanner...", "Striscione nome...", "Rótulo de Nombre..." } },
	{ "Name Banner", { "ネームバナー", "Bannière de nom", "Namensbanner", "Striscione nome", "Rótulo de Nombre" } },
	{ "Show Name Banner", { "ネームバナーの表示", "Afficher bannière", "Namensbanner zeigen", "Mostra striscione", "Mostrar Rótulo" } },
	{ "Banner Name", { "バナーの名前", "Nom affiché", "Bannername", "Nome striscione", "Nombre del Rótulo" } },
	{ "Color", { "カラー", "Couleur", "Farbe", "Colore", "Color" } },

	// Combat Simulator: weapons
	{ "Select Weapons", { "ウェポンの選択", "Choix des armes", "Waffen wählen", "Seleziona armi", "Elegir Armas" } },
	{ "Random From", { "ランダムの範囲", "Hasard parmi", "Zufällig aus", "A caso tra", "Aleatorio de" } },
	{ "Auto Random", { "自動ランダム", "Hasard auto", "Auto-Zufall", "A caso auto", "Aleatorio Auto" } },
	{ "Random Preset", { "ランダムプリセット", "Présél. au hasard", "Zufällige Voreinst.", "Impostazione a caso", "Predefinido Aleatorio" } },
	{ "Select Dark", { "パーフェクトダークを選択", "Choisir: Dark", "Dark wählen", "Seleziona Dark", "Elegir Dark" } },
	{ "Select Classic", { "クラシックを選択", "Choisir: classiques", "Klassische wählen", "Seleziona classiche", "Elegir Clásicas" } },
	{ "Alt Fires", { "武器モード", "Fonctions armes", "Waffenfunktionen", "Funzioni armi", "Funciones de Armas" } },
	{ "Primary Only", { "第１モードのみ", "Principale seule", "Nur primär", "Solo primaria", "Sólo Primaria" } },
	{ "Secondary Only", { "第２モードのみ", "Secondaire seule", "Nur sekundär", "Solo secondaria", "Sólo Secundaria" } },
	{ "Save Preset", { "プリセットのセーブ", "Sauver présél.", "Voreinst. speichern", "Salva impostazione", "Guardar Predefinido" } },
	{ "Load Preset", { "プリセットのロード", "Charger présél.", "Voreinst. laden", "Carica impostazione", "Cargar Predefinido" } },
	{ "Enter the preset name:", { "プリセット名の入力：", "Nom de la présélection:", "Namen der Voreinst. eingeben:", "Digita il nome:", "Introduce el nombre:" } },
	{ "No saved presets.", { "セーブされたプリセットはありません", "Aucune présélection.", "Keine Voreinstellungen.", "Nessuna impostazione.", "No hay predefinidos." } },
	{ "Load", { "ロード", "Charger", "Laden", "Carica", "Cargar" } },
	{ "Delete", { "消去", "Effacer", "Löschen", "Elimina", "Borrar" } },
	{ "Menu Alt: Next Category", { "メニューＡＬＴ：カテゴリー切り替え", "Alt menu: catégorie suivante", "Menü-Alt: Nächste Kategorie", "Alt menu: categoria successiva", "Alt Menú: Siguiente Categoría" } }, // MOD: arena categories
	{ "Menu Alt: Toggle Presets", { "メニューＡＬＴ：プリセット切り替え", "Alt menu: présélections", "Menü-Alt: Voreinstellungen", "Alt menu: impostazioni", "Alt Menú: Predefinidos" } },

	// Combat Simulator: simulants
	{ "Configure Simulants...", { "まとめて設定", "Régler les Simulants...", "Simulanten einstellen...", "Imposta replicanti...", "Ajustar Simulantes..." } }, // (in Simulants: the title says it all)
	{ "Configure Simulants", { "シミュラントをまとめて設定", "Régler les Simulants", "Simulanten einstellen", "Imposta replicanti", "Ajustar Simulantes" } },
	{ "Rename Simulant...", { "シミュラント名の変更", "Renommer Simulant...", "Simulant umbenennen...", "Rinomina replicante...", "Renombrar Simulante..." } },
	{ "Rename Simulant", { "シミュラント名の変更", "Renommer Simulant", "Simulant umbenennen", "Rinomina replicante", "Renombrar Simulante" } },
	{ "Random Character", { "ランダムキャラクター", "Personnage au hasard", "Zufälliger Charakter", "Personaggio a caso", "Personaje Aleatorio" } },
	{ "Reset Name", { "名前を元に戻す", "Nom d'origine", "Name zurücksetzen", "Nome originale", "Nombre Original" } },
	{ "Copy Simulant", { "シミュラントのコピー", "Copier Simulant", "Simulant kopieren", "Copia replicante", "Copiar Simulante" } },
	{ "Randomize Body", { "体をランダム", "Corps au hasard", "Körper zufällig", "Corpo a caso", "Cuerpo Aleatorio" } },
	{ "Randomize Heights", { "身長をランダム", "Tailles au hasard", "Größen zufällig", "Altezze a caso", "Alturas Aleatorias" } },
	{ "Names", { "ネーム", "Noms", "Namen", "Nomi", "Nombres" } },
	{ "Fill From", { "強さ（下限）", "Niveau min.", "Stufe von", "Livello da", "Nivel Desde" } },
	{ "Fill To", { "強さ（上限）", "Niveau max.", "Stufe bis", "Livello a", "Nivel Hasta" } },
	{ "Type", { "タイプ", "Type", "Typ", "Tipo", "Tipo" } },
	{ "Fill", { "追加", "Ajouter", "Hinzufügen", "Aggiungi", "Añadir" } },
	{ "Done!", { "完了！", "Terminé!", "Fertig!", "Fatto!", "¡Hecho!" } },
	{ "All (Classic Weapons)", { "全て", "Toutes", "Alle", "Tutte", "Todas" } }, // Classic Weapons' All (the weapons: modjpnTextAs)
	{ "%d simulant added.", { "シミュラントを%D人追加しました", "%d simulant ajouté.", "%d Simulant hinzugefügt.", "%d replicante aggiunto.", "%d simulante añadido." } },
	{ "%d simulants added.", { "シミュラントを%D人追加しました", "%d simulants ajoutés.", "%d Simulanten hinzugefügt.", "%d replicanti aggiunti.", "%d simulantes añadidos." } },
	{ "No free simulant slots.", { "シミュラントの空きがありません", "Plus de place pour Simulants.", "Kein Platz für Simulanten.", "Nessun posto per replicanti.", "No quedan huecos de Simulante." } },

	// Combat Simulator: soundtrack
	{ "Map Tunes", { "アリーナの曲", "Musiques de l'arène", "Arena-Sounds", "Brani della scena", "Melodías de la Arena" } },
	{ "Select Tunes", { "曲を選ぶ", "Choisir musiques", "Musik wählen", "Scegli brani", "Elegir Melodías" } },
	{ "No Death Music", { "やられた時の曲無し", "Sans musique de mort", "Keine Todesmusik", "Niente musica morte", "Sin Música de Muerte" } },
	{ "Random PD", { "ランダム（ＰＤ）", "Hasard PD", "Zufällig PD", "A caso PD", "Aleatorio PD" } },
	{ "Random GE", { "ランダム（ＧＥ）", "Hasard GE", "Zufällig GE", "A caso GE", "Aleatorio GE" } },
	{ "Select PD", { "曲の選択（ＰＤ）", "Choix PD", "Wähle PD", "Seleziona PD", "Elegir PD" } },
	{ "Select GE", { "曲の選択（ＧＥ）", "Choix GE", "Wähle GE", "Seleziona GE", "Elegir GE" } },

	// Combat Simulator: Manage Settings
	{ "Manage Settings", { "ゲーム設定の管理", "Gérer les param.", "Einstellungen verwalten", "Gestisci impostazioni", "Gestionar Parám." } },
	{ "Manage Setup", { "ゲーム設定の管理", "Gérer les param.", "Einstellung verwalten", "Gestisci impostazione", "Gestionar Parám." } },
	{ "Set Default", { "デフォルトに設定", "Par défaut", "Als Standard", "Rendi predefinita", "Usar por Defecto" } },
	{ "Clear Default", { "デフォルトを解除", "Plus par défaut", "Standard aufheben", "Non predefinita", "Quitar por Defecto" } },
	{ "Rename", { "名前の変更", "Renommer", "Umbenennen", "Rinomina", "Renombrar" } },
	{ "Import/Export", { "インポート／エクスポート", "Importer/Exporter", "Import/Export", "Importa/Esporta", "Importar/Exportar" } },
	{ "Import Settings", { "ゲーム設定のインポート", "Importer param.", "Einstellungen importieren", "Importa impostazioni", "Importar Parám." } },
	{ "Export Settings", { "ゲーム設定のエクスポート", "Exporter param.", "Einstellungen exportieren", "Esporta impostazioni", "Exportar Parám." } },
	{ "Import", { "インポート", "Importer", "Importieren", "Importa", "Importar" } },
	{ "Export", { "エクスポート", "Exporter", "Exportieren", "Esporta", "Exportar" } },
	{ "Delete Setup", { "ゲーム設定の消去", "Effacer param.", "Einstellung löschen", "Elimina impostazione", "Borrar Parám." } },
	{ "Delete Preset", { "プリセットの消去", "Effacer présél.", "Voreinst. löschen", "Elimina impostazione", "Borrar Predefinido" } }, // MOD: preset delete confirmation
	{ "Delete Preset?", { "プリセットを消去しますか？", "Effacer la présél.?", "Voreinst. löschen?", "Eliminare impostazione?", "¿Borrar Predefinido?" } },
	{ "Delete Setup?", { "ゲーム設定を消去しますか？", "Effacer ces param.?", "Einstellung löschen?", "Eliminare impostazione?", "¿Borrar Parám.?" } },
	{ "Setup Name:", { "ゲーム設定名：", "Nom des param.:", "Name der Einstellung:", "Nome impostazione:", "Nombre de Parám.:" } },
	{ "Enter the setup name:", { "ゲーム設定名の入力：", "Nom des param.:", "Namen der Einstellung eingeben:", "Digita il nome:", "Introduce el nombre:" } },
	{ "Save over your\noriginal setup?", { "元のゲーム設定に\n上書きしますか？", "Remplacer les\nparam. d'origine?", "Ursprüngliche Einstellung\nüberschreiben?", "Sovrascrivere\nl'impostazione originale?", "¿Sobrescribir los\nparám. originales?" } },
	{ "Name Conflicts", { "同名のゲーム設定", "Noms identiques", "Gleiche Namen", "Nomi uguali", "Nombres Repetidos" } },
	{ "How to resolve setups\nwith the same name?", { "同名のゲーム設定を\nどうしますか？", "Que faire des param.\nportant le même nom?", "Was tun mit Einstellungen\ngleichen Namens?", "Cosa fare con impostazioni\ncon lo stesso nome?", "¿Qué hacer con parám.\ncon el mismo nombre?" } },
	{ "Add", { "追加", "Ajouter", "Hinzufügen", "Aggiungi", "Añadir" } },
	{ "Overwrite", { "上書き", "Remplacer", "Überschreiben", "Sovrascrivi", "Sobrescribir" } },
	{ "Unable to write the setup file", { "ゲーム設定ファイルを書き込めません", "Fichier des param. non écrit", "Datei nicht geschrieben", "File non scritto", "No se pudo escribir el fichero" } },
	{ "Unable to write\nsetup file", { "ゲーム設定ファイルを\n書き込めません", "Fichier des param.\nnon écrit", "Einstellungsdatei\nnicht geschrieben", "File impostazioni\nnon scritto", "No se pudo escribir\nel fichero" } },
	{ "Number of setups exceeds %d", { "ゲーム設定の数が%dを超えています", "Plus de %d param.", "Mehr als %d Einstellungen", "Più di %d impostazioni", "Más de %d parám." } },
	{ "No import file found.\nPlace the file %s.bin\nin saves/multiplayer\n(or next to the game's exe)", { "インポートファイルがありません\n%s.binを\nsaves/multiplayerに置いて下さい\n（またはゲームのexeと同じ場所）", "Aucun fichier à importer.\nPlacez le fichier %s.bin\ndans saves/multiplayer\n(ou près de l'exe du jeu)", "Keine Importdatei.\nLege die Datei %s.bin\nin saves/multiplayer\n(oder neben die exe des Spiels)", "Nessun file da importare.\nMetti il file %s.bin\nin saves/multiplayer\n(o accanto all'exe del gioco)", "No hay fichero que importar.\nPon el fichero %s.bin\nen saves/multiplayer\n(o junto al exe del juego)" } },
	// MOD: setup import/export - setups needing mods that aren't here
	{ "Missing Mods", { "足りないMOD", "Mods manquants", "Fehlende Mods", "Mod mancanti", "Mods que faltan" } },
	{ "Setups marked * need mods that\naren't here:\n%s\nImported, they use the game's\nown arena, weapons and characters.", { "*のついたセットアップには\nここにないMODが必要です：\n%s\nインポートすると、ゲーム本来の\nステージ、武器、キャラクターになります。", "Les réglages marqués * ont besoin\nde mods absents :\n%s\nImportés, ils utilisent l'arène,\nles armes et les persos du jeu.", "Mit * markierte Einstellungen\nbrauchen fehlende Mods:\n%s\nImportiert nutzen sie Arena,\nWaffen und Figuren des Spiels.", "Le impostazioni con * richiedono\nmod che mancano:\n%s\nImportate, usano arena, armi\ne personaggi del gioco.", "Los ajustes con * necesitan\nmods que faltan:\n%s\nImportados, usan el escenario,\nlas armas y los personajes del juego." } },
	{ "File %s.bin\nwritten to the folder 'exported'", { "%s.binを\n「exported」フォルダに書き込みました", "Fichier %s.bin\nécrit dans le dossier 'exported'", "Datei %s.bin\nim Ordner 'exported' gespeichert", "File %s.bin\nscritto nella cartella 'exported'", "Fichero %s.bin\nescrito en la carpeta 'exported'" } },

	// Main menu and pause menus
	{ "Extended", { "拡張オプション", "Avancé", "Erweitert", "Avanzate", "Avanzado" } },
	{ "Custom Missions", { "カスタムミッション", "Missions perso.", "Eigene Missionen", "Missioni personali", "Misiones Personalizadas" } },
	{ "Surround Setup", { "サラウンド設定", "Réglages surround", "Surround-Einstellung", "Impostazioni surround", "Ajustes Surround" } },
	{ "Exit Game", { "ゲーム終了", "Quitter le jeu", "Spiel verlassen", "Esci dal gioco", "Salir del Juego" } },
	{ "Are you sure you want to exit?", { "本当にゲームを終了しますか？", "Voulez-vous vraiment quitter?", "Wirklich beenden?", "Vuoi davvero uscire?", "¿Seguro que quieres salir?" } },
	{ "Unlock Everything", { "全てアンロック", "Tout débloquer", "Alles freischalten", "Sblocca tutto", "Desbloquear Todo" } },
	{ "Unlocks all cheats, weapons, missions, challenges and combat simulator items.", { "全てのチート、武器、ミッション、チャレンジ、コンバットシミュレータのアイテムをアンロックします。", "Débloque triches, armes, missions, challenges et objets du simulateur de combat.", "Schaltet alle Cheats, Waffen, Missionen, Challenges und Kampfsimulator-Items frei.", "Sblocca trucchi, armi, missioni, sfide e strumenti del simulatore lotta.", "Desbloquea trucos, armas, misiones, desafíos y objetos del simulador de combate." } },
	{ "Are you sure?\n\nThis will overwrite any progress\nsaved to the current profile.", { "よろしいですか？\n\n現在のファイルにセーブされた\n進行状況は上書きされます。", "Vous êtes sûr?\n\nLa progression sauvegardée\ndans ce profil sera remplacée.", "Sicher?\n\nDer gespeicherte Fortschritt\ndieses Profils wird überschrieben.", "Sei sicuro?\n\nI progressi salvati in questo\nprofilo saranno sovrascritti.", "¿Seguro?\n\nSe sobrescribirá el progreso\nguardado en este perfil." } },
	{ "Unlock All Doors", { "全てのドアを開ける", "Ouvrir toutes les portes", "Alle Türen öffnen", "Apri tutte le porte", "Abrir Todas las Puertas" } },
	{ "Enemy GoldenEye Weapons", { "敵のゴールデンアイ武器", "Armes GoldenEye ennemies", "Feindliche GoldenEye-Waffen", "Armi GoldenEye nemiche", "Armas GoldenEye Enemigas" } }, // MOD: Enemy GoldenEye Weapons
	{ "Deadly Punch", { "必殺パンチ", "Poing mortel", "Tödlicher Schlag", "Pugno letale", "Puñetazo Mortal" } },
	{ "All Guns", { "全ての武器", "Toutes les armes", "Alle Waffen", "Tutte le armi", "Todas las Armas" } },
	// HD text (hdtext.c, optionsmenu.c): its font is for the Latin letters (Japanese's own font is
	// supplied), the note when Handel Gothic isn't in data/fonts
	{ "HD Text", { "HDテキスト", "Texte HD", "HD-Text", "Testo HD", "Texto HD" } },
	{ "HD Text Font", { "HDフォント（ローマ字）", "Police HD", "HD-Schrift", "Font HD", "Fuente HD" } },
	{ "Handel Gothic Not Found", { "Handel Gothicが見つかりません", "Handel Gothic introuvable", "Handel Gothic nicht gefunden", "Handel Gothic non trovato", "Handel Gothic no encontrada" } },
	{ "Handel Gothic is the font used by the", { "Handel GothicはN64版でローマ字に", "Handel Gothic est la police du jeu N64", "Handel Gothic ist die Schrift des N64-", "Handel Gothic è il font del gioco N64", "Handel Gothic es la fuente del juego" } },
	{ "original N64 title, it's recommended for", { "使われた書体で、オリジナルに近い", "d'origine, conseillée pour un rendu", "Originals und für den echten Look", "originale, consigliato per un aspetto", "original de N64, recomendada para un" } },
	{ "an authentic look. It's a commercial font,", { "見た目になります。製品の書体のため", "authentique. C'est une police commerciale,", "empfohlen. Als kommerzielle Schrift kann", "fedele. È un font commerciale, quindi", "aspecto auténtico. Es una fuente comercial," } },
	{ "so it can't be included with the download.", { "ダウンロードには入れられません。", "elle ne peut donc pas être fournie.", "sie nicht mitgeliefert werden.", "non può essere incluso nel download.", "así que no puede incluirse en la descarga." } },
	{ "Get a copy and put its .ttf or .otf file", { "入手した.ttfか.otfのファイルを", "Procurez-vous-en une copie et mettez son", "Lege eine .ttf- oder .otf-Datei davon in", "Procurane una copia e metti il file .ttf", "Consigue una copia y pon su archivo .ttf" } },
	{ "in the game's data/fonts folder (with", { "ゲームのdata/fontsフォルダに", "fichier .ttf ou .otf dans data/fonts", "den Ordner data/fonts des Spiels (mit", "o .otf nella cartella data/fonts del gioco", "u .otf en la carpeta data/fonts del juego" } },
	{ "\"handel\" in its name). Until then, Inter", { "（名前に\"handel\"を付けて）置いてください。", "(avec \"handel\" dans son nom). En attendant,", "\"handel\" im Namen). Bis dahin wird Inter", "(con \"handel\" nel nome). Fino ad allora", "(con \"handel\" en el nombre). Mientras," } },
	{ "is used.", { "それまではローマ字にInterを使います。", "Inter est utilisée.", "verwendet.", "si usa Inter.", "se usa Inter." } },
	{ "OK", { "ＯＫ", "OK", "OK", "OK", "OK" } },

	// Extended
	{ "Extended Options", { "拡張オプション", "Options avancées", "Erweiterte Optionen", "Opzioni avanzate", "Opciones Avanzadas" } },
	{ "Video", { "ビデオ", "Vidéo", "Video", "Video", "Vídeo" } },
	{ "Audio", { "オーディオ", "Audio", "Audio", "Audio", "Audio" } },
	{ "Mouse", { "マウス", "Souris", "Maus", "Mouse", "Ratón" } },
	{ "Controller", { "コントローラ", "Manette", "Controller", "Controller", "Mando" } },
	{ "Game", { "ゲーム", "Jeu", "Spiel", "Gioco", "Juego" } },
	{ "Key Bindings", { "キー設定", "Touches", "Tastenbelegung", "Tasti", "Teclas" } },
	{ "Physics", { "物理", "Physique", "Physik", "Fisica", "Física" } },
	{ "Mods", { "ＭＯＤ", "Mods", "Mods", "Mod", "Mods" } },
	{ "Select Player", { "プレイヤー選択", "Choix du joueur", "Spieler wählen", "Scegli giocatore", "Elegir Jugador" } },

	// Extended: Mouse
	{ "Extended Mouse Options", { "拡張マウス設定", "Options souris", "Maus-Optionen", "Opzioni mouse", "Opciones de Ratón" } },
	{ "Mouse Enabled", { "マウスを使う", "Souris activée", "Maus an", "Mouse attivo", "Ratón Activado" } },
	{ "Mouse Aim Lock", { "マウス照準ロック", "Visée souris bloquée", "Maus-Zielsperre", "Blocco mira mouse", "Bloqueo de Apuntado" } },
	{ "Mouse Lock Mode", { "マウスロックモード", "Capture souris", "Maus-Sperrmodus", "Blocco mouse", "Captura de Ratón" } },
	{ "Mouse Menu Navigation", { "マウスでメニュー操作", "Souris dans les menus", "Maus im Menü", "Mouse nei menu", "Ratón en Menús" } },
	{ "Mouse Speed X", { "マウス速度 X", "Vitesse souris X", "Maustempo X", "Velocità mouse X", "Velocidad Ratón X" } },
	{ "Mouse Speed Y", { "マウス速度 Y", "Vitesse souris Y", "Maustempo Y", "Velocità mouse Y", "Velocidad Ratón Y" } },
	{ "Crosshair Speed X", { "照準速度 X", "Vitesse viseur X", "Fadenkreuztempo X", "Velocità mirino X", "Velocidad Mirilla X" } },
	{ "Crosshair Speed Y", { "照準速度 Y", "Vitesse viseur Y", "Fadenkreuztempo Y", "Velocità mirino Y", "Velocidad Mirilla Y" } },
	{ "Radial Menu Speed", { "ラジアルメニュー速度", "Vitesse menu radial", "Radialmenü-Tempo", "Velocità menu radiale", "Velocidad Menú Radial" } },
	{ "Always Off", { "常にオフ", "Toujours non", "Immer aus", "Sempre no", "Siempre No" } },
	{ "Always On", { "常にオン", "Toujours oui", "Immer ein", "Sempre sì", "Siempre Sí" } },

	// Extended: Controller
	{ "Player %d Controller Options", { "プレイヤー%D　コントローラ設定", "Manette joueur %d", "Controller Spieler %d", "Controller giocatore %d", "Mando Jugador %d" } },
	{ "Analog Movement", { "アナログ移動", "Mouvement analogique", "Analoge Bewegung", "Movimento analogico", "Movimiento Analógico" } },
	{ "Swap Sticks", { "スティック入れ替え", "Inverser sticks", "Sticks tauschen", "Inverti levette", "Intercambiar Sticks" } },
	{ "Stick Settings...", { "スティック設定", "Réglages sticks...", "Stick-Einstellungen...", "Impostazioni levette...", "Ajustes de Sticks..." } },
	{ "Vibration", { "振動", "Vibrations", "Vibration", "Vibrazione", "Vibración" } },
	{ "Analog Stick Settings", { "アナログスティック設定", "Réglages sticks", "Stick-Einstellungen", "Impostazioni levette", "Ajustes de Sticks" } },
	{ "LStick Scale X", { "Ｌスティック倍率 X", "Echelle stick G X", "L-Stick Skala X", "Scala levetta S X", "Escala Stick I X" } },
	{ "LStick Scale Y", { "Ｌスティック倍率 Y", "Echelle stick G Y", "L-Stick Skala Y", "Scala levetta S Y", "Escala Stick I Y" } },
	{ "RStick Scale X", { "Ｒスティック倍率 X", "Echelle stick D X", "R-Stick Skala X", "Scala levetta D X", "Escala Stick D X" } },
	{ "RStick Scale Y", { "Ｒスティック倍率 Y", "Echelle stick D Y", "R-Stick Skala Y", "Scala levetta D Y", "Escala Stick D Y" } },
	{ "LStick Deadzone X", { "Ｌスティックのデッドゾーン X", "Zone morte stick G X", "L-Stick Totzone X", "Zona morta levetta S X", "Zona Muerta Stick I X" } },
	{ "LStick Deadzone Y", { "Ｌスティックのデッドゾーン Y", "Zone morte stick G Y", "L-Stick Totzone Y", "Zona morta levetta S Y", "Zona Muerta Stick I Y" } },
	{ "RStick Deadzone X", { "Ｒスティックのデッドゾーン X", "Zone morte stick D X", "R-Stick Totzone X", "Zona morta levetta D X", "Zona Muerta Stick D X" } },
	{ "RStick Deadzone Y", { "Ｒスティックのデッドゾーン Y", "Zone morte stick D Y", "R-Stick Totzone Y", "Zona morta levetta D Y", "Zona Muerta Stick D Y" } },

	// Extended: Video
	{ "Extended Video Options", { "拡張ビデオ設定", "Options vidéo avancées", "Erweiterte Video-Optionen", "Opzioni video avanzate", "Opciones de Vídeo Avanzadas" } },
	{ "Full Screen Mode", { "フルスクリーンモード", "Mode plein écran", "Vollbildmodus", "Modo schermo intero", "Modo Pantalla Completa" } },
	{ "Windowed", { "ウィンドウ", "Fenêtré", "Fenster", "Finestra", "Ventana" } },
	{ "Borderless", { "ボーダーレス", "Sans bordure", "Randlos", "Senza bordi", "Sin Bordes" } },
	{ "Exclusive", { "排他", "Exclusif", "Exklusiv", "Esclusivo", "Exclusivo" } },
	{ "Resolution", { "解像度", "Résolution", "Auflösung", "Risoluzione", "Resolución" } },
	{ "Center Window", { "ウィンドウを中央に", "Centrer la fenêtre", "Fenster zentrieren", "Centra finestra", "Centrar Ventana" } },
	{ "Renderer", { "レンダラー", "Rendu", "Renderer", "Renderer", "Renderizador" } }, // MOD: vulkan renderer
	{ "OpenGL (restart)", { "OpenGL（再起動）", "OpenGL (redémarrer)", "OpenGL (Neustart)", "OpenGL (riavvio)", "OpenGL (reiniciar)" } },
	{ "Vulkan (restart)", { "Vulkan（再起動）", "Vulkan (redémarrer)", "Vulkan (Neustart)", "Vulkan (riavvio)", "Vulkan (reiniciar)" } },
	{ "Anti-aliasing", { "アンチエイリアス", "Anticrénelage", "Kantenglättung", "Antialiasing", "Antialiasing" } },
	{ "Vsync", { "Ｖシンク", "Synchro verticale", "VSync", "VSync", "Sincronía Vertical" } },
	{ "No Tearing (Vsync Off)", { "ティアリング防止（Ｖシンクオフ時）", "Sans déchirement (VSync désactivée)", "Kein Tearing (VSync aus)", "Niente tearing (VSync off)", "Sin Tearing (VSync Desactivado)" } },
	{ "Adaptive", { "アダプティブ", "Adaptative", "Adaptiv", "Adattivo", "Adaptativa" } },
	{ "On (%d frames)", { "オン（%dフレーム）", "Oui (%d images)", "Ein (%d Bilder)", "Sì (%d fotogrammi)", "Sí (%d fotogramas)" } },
	{ "Framerate Limit", { "フレームレート上限", "Limite d'images/s", "Bildraten-Limit", "Limite fotogrammi", "Límite de FPS" } },
	{ "Uncap Tickrate", { "ティックレート無制限", "Logique sans limite", "Ticks unbegrenzt", "Tick illimitati", "Ticks sin Límite" } },
	{ "Display FPS", { "ＦＰＳの表示", "Afficher FPS", "FPS anzeigen", "Mostra FPS", "Mostrar FPS" } },
	{ "Texture Filtering", { "テクスチャフィルタ", "Filtrage textures", "Texturfilter", "Filtro texture", "Filtrado de Texturas" } },
	{ "GUI Texture Filtering", { "ＧＵＩテクスチャフィルタ", "Filtrage menus", "Menü-Texturfilter", "Filtro texture menu", "Filtrado de Menús" } },
	{ "Anisotropic Filtering", { "異方性フィルタ", "Filtrage anisotrope", "Anisotroper Filter", "Filtro anisotropico", "Filtrado Anisotrópico" } },
	{ "Nearest", { "ニアレスト", "Proche", "Nächster", "Vicino", "Cercano" } },
	{ "Bilinear", { "バイリニア", "Bilinéaire", "Bilinear", "Bilineare", "Bilineal" } },
	{ "Three Point", { "３点", "Trois points", "Drei Punkte", "Tre punti", "Tres Puntos" } },
	{ "Decal Limit", { "デカールの上限", "Limite d'impacts", "Spuren-Limit", "Limite segni", "Límite de Marcas" } },
	{ "Disable Decals", { "デカールなし", "Aucun impact", "Keine Spuren", "Nessun segno", "Sin marcas" } },
	{ "Vanilla", { "オリジナル", "Origine", "Original", "Originale", "Original" } },
	{ "Unlimited", { "無制限", "Illimité", "Unbegrenzt", "Illimitato", "Ilimitado" } },
	{ "HUD Centering", { "ＨＵＤを中央に", "Centrer l'affichage", "HUD zentrieren", "Centra HUD", "Centrar HUD" } },
	{ "GE64-style Muzzle Flashes", { "ＧＥ６４風マズルフラッシュ", "Eclairs façon GE64", "Mündungsfeuer wie GE64", "Fiammate stile GE64", "Fogonazos Estilo GE64" } },
	{ "Muzzle Flash Flicker", { "マズルフラッシュ点滅", "Clignotement des éclairs", "Mündungsfeuer-Flackern", "Fiammate intermittenti", "Fogonazos Intermitentes" } },
	{ "GE", { "ＧＥ", "GE", "GE", "GE", "GE" } },
	{ "Fast Messages", { "高速メッセージ", "Messages rapides", "Schnelle Meldungen", "Messaggi rapidi", "Mensajes Rápidos" } },
	{ "Splitscreen Light Glares", { "画面分割時の光のまぶしさ", "Halos en écran partagé", "Lichtblenden geteilt", "Bagliori schermo diviso", "Destellos en Pantalla Partida" } },
	{ "Explosion Shake", { "爆発のゆれ", "Secousse explosions", "Explosionsbeben", "Scossa esplosioni", "Temblor de Explosiones" } },
	{ "Maximum Explosions", { "爆発の最大数", "Explosions max.", "Max. Explosionen", "Esplosioni max.", "Explosiones Máx." } },
	{ "Glare Brightness", { "光のまぶしさ", "Intensité des halos", "Blendenhelligkeit", "Intensità bagliori", "Brillo de Destellos" } },
	{ "Overexposure Scale", { "露出オーバーの強さ", "Surexposition", "Überbelichtung", "Sovraesposizione", "Sobreexposición" } },

	// Extended: Audio
	{ "Extended Audio Options", { "拡張オーディオ設定", "Options audio avancées", "Erweiterte Audio-Optionen", "Opzioni audio avanzate", "Opciones de Audio Avanzadas" } },
	{ "Disable MP Death Music", { "やられた時の曲無し（コンバット）", "Sans musique de mort (multi)", "Keine Todesmusik (Multi)", "Niente musica morte (multi)", "Sin Música de Muerte (Multi)" } },
	{ "Levels...", { "音量", "Niveaux...", "Pegel...", "Livelli...", "Niveles..." } },
	{ "Levels", { "音量", "Niveaux", "Pegel", "Livelli", "Niveles" } },
	{ "Set Sound to Surround in the Audio options", { "オーディオ設定でサラウンドを選んで下さい", "Choisissez Surround dans les options audio", "Stelle im Audio-Menü Surround ein", "Scegli Surround nelle opzioni audio", "Elige Surround en las opciones de audio" } },
	{ "5.1 Surround Output", { "5.1サラウンド出力", "Sortie surround 5.1", "5.1-Surround-Ausgabe", "Uscita surround 5.1", "Salida Surround 5.1" } },
	{ "Output: 5.1 (device has %d channels)", { "出力：5.1（デバイスは%dチャンネル）", "Sortie: 5.1 (appareil: %d canaux)", "Ausgabe: 5.1 (Gerät: %d Kanäle)", "Uscita: 5.1 (dispositivo: %d canali)", "Salida: 5.1 (dispositivo: %d canales)" } },
	{ "Output: Stereo, Dolby Surround", { "出力：ステレオ、ドルビーサラウンド", "Sortie: stéréo, Dolby Surround", "Ausgabe: Stereo, Dolby Surround", "Uscita: stereo, Dolby Surround", "Salida: Estéreo, Dolby Surround" } },
	{ "Speaker Test: %s", { "スピーカーテスト：%s", "Test enceintes: %s", "Lautsprechertest: %s", "Prova altoparlanti: %s", "Prueba de Altavoces: %s" } },
	{ "Speaker Test", { "スピーカーテスト", "Test enceintes", "Lautsprechertest", "Prova altoparlanti", "Prueba de Altavoces" } },
	// MOD: sound test
	{ "Sound Test...", { "サウンドテスト", "Test sonore...", "Soundtest...", "Test audio...", "Prueba de sonido..." } },
	{ "Sound Test", { "サウンドテスト", "Test sonore", "Soundtest", "Test audio", "Prueba de sonido" } },
	{ "Music...", { "ミュージック", "Musique...", "Musik...", "Musica...", "Música..." } },
	{ "Music", { "ミュージック", "Musique", "Musik", "Musica", "Música" } },
	{ "Sound Effects...", { "効果音", "Effets sonores...", "Soundeffekte...", "Effetti sonori...", "Efectos de sonido..." } },
	{ "Sound Effects", { "効果音", "Effets sonores", "Soundeffekte", "Effetti sonori", "Efectos de sonido" } },
	{ "Voice Clips...", { "ボイス", "Voix...", "Stimmen...", "Voci...", "Voces..." } },
	{ "Voice Clips", { "ボイス", "Voix", "Stimmen", "Voci", "Voces" } },
	{ "Playing: %s", { "再生中：%s", "Lecture: %s", "Läuft: %s", "In riproduzione: %s", "Sonando: %s" } },
	{ "Stop", { "停止", "Arrêter", "Stopp", "Ferma", "Detener" } },
	{ "Front Left", { "左フロント", "Avant gauche", "Vorne links", "Anteriore sinistro", "Frontal Izquierdo" } },
	{ "Front Right", { "右フロント", "Avant droit", "Vorne rechts", "Anteriore destro", "Frontal Derecho" } },
	{ "Center", { "センター", "Centre", "Mitte", "Centrale", "Central" } },
	{ "Subwoofer", { "サブウーファー", "Caisson de basses", "Subwoofer", "Subwoofer", "Subwoofer" } },
	{ "Rear Left", { "左リア", "Arrière gauche", "Hinten links", "Posteriore sinistro", "Trasero Izquierdo" } },
	{ "Rear Right", { "右リア", "Arrière droit", "Hinten rechts", "Posteriore destro", "Trasero Derecho" } },

	// Extended: Game
	{ "Player %d Game Options", { "プレイヤー%D　ゲーム設定", "Jeu joueur %d", "Spiel Spieler %d", "Gioco giocatore %d", "Juego Jugador %d" } },
	{ "Crouch Mode", { "しゃがみモード", "Mode accroupi", "Duck-Modus", "Modo accovacciato", "Modo Agacharse" } },
	{ "Analog", { "アナログ", "Analogique", "Analog", "Analogico", "Analógico" } },
	{ "Toggle + Analog", { "切り替え＋アナログ", "Alt. + analogique", "Umschalten + Analog", "Attiva/Disattiva + analogico", "Cambiar + Analógico" } },
	{ "Vert FOV", { "縦の視野角", "Champ de vision V.", "Vert. Sichtfeld", "Campo visivo vert.", "Campo de Visión V." } },
	{ "Crosshair Sway", { "照準のゆれ", "Balancement viseur", "Fadenkreuz-Schwanken", "Oscillazione mirino", "Balanceo de Mirilla" } },
	{ "Crosshair Edge Deadzone", { "照準の端のデッドゾーン", "Zone morte bord viseur", "Fadenkreuz-Randtotzone", "Zona morta bordo mirino", "Zona Muerta Borde Mirilla" } },
	{ "Crosshair Size", { "照準のサイズ", "Taille viseur", "Fadenkreuzgröße", "Dimensioni mirino", "Tamaño de Mirilla" } },
	{ "Set to Default", { "標準に戻す", "Par défaut", "Standard", "Predefinito", "Por Defecto" } },
	{ "Custom Color...", { "カスタムカラー...", "Couleur perso...", "Eigene Farbe...", "Colore personalizzato...", "Color Personalizado..." } },
	{ "Custom Color", { "カスタムカラー", "Couleur perso", "Eigene Farbe", "Colore personalizzato", "Color Personalizado" } },
	{ "Crosshair Color", { "照準のカラー", "Couleur viseur", "Fadenkreuzfarbe", "Colore mirino", "Color de Mirilla" } },
	{ "Crosshair Color...", { "照準のカラー", "Couleur viseur...", "Fadenkreuzfarbe...", "Colore mirino...", "Color de Mirilla..." } },
	{ "Crosshair Color by Health", { "体力で照準のカラーを変える", "Couleur viseur selon santé", "Fadenkreuzfarbe nach Gesundheit", "Colore mirino per salute", "Color de Mirilla por Salud" } },
	{ "On (Green)", { "オン（グリーン）", "Oui (vert)", "Ein (Grün)", "Sì (verde)", "Sí (Verde)" } },
	{ "On (White)", { "オン（ホワイト）", "Oui (blanc)", "Ein (Weiß)", "Sì (bianco)", "Sí (Blanco)" } },
	{ "Use Key Reloads", { "アクションでリロード", "Action recharge", "Aktion lädt nach", "Azione ricarica", "Acción Recarga" } },
	{ "Left-Handed", { "左利き", "Gaucher", "Linkshänder", "Mancino", "Zurdo" } },
	{ "Body Awareness", { "自分の体の表示", "Voir son corps", "Eigener Körper", "Vedi il tuo corpo", "Ver tu Cuerpo" } },

	// Extended: Key Bindings
	{ "Player %d Bindings", { "プレイヤー%D　キー設定", "Touches joueur %d", "Tasten Spieler %d", "Tasti giocatore %d", "Teclas Jugador %d" } },
	{ "Press new key or button...", { "新しいキーかボタンを押して下さい…", "Appuyez sur une touche...", "Neue Taste drücken...", "Premi un tasto...", "Pulsa una tecla o botón..." } },
	{ "ESC to cancel, DEL to remove binding", { "ESCでキャンセル、DELで割り当て解除", "ECHAP: annuler, SUPPR: effacer", "ESC: Abbruch, ENTF: Löschen", "ESC: annulla, CANC: elimina", "ESC: Cancelar, SUPR: Borrar" } },
	{ "Bind", { "割り当て", "Attribuer", "Belegen", "Assegna", "Asignar" } },
	{ "Fire [ZT]", { "撃つ [ZT]", "Tir [ZT]", "Feuer [ZT]", "Fuoco [ZT]", "Disparar [ZT]" } },
	{ "Fire Mode [LT]", { "武器モード [LT]", "Fonction arme [LT]", "Waffenfunktion [LT]", "Funzione arma [LT]", "Función Arma [LT]" } },
	{ "Aim Mode [RT]", { "照準 [RT]", "Viser [RT]", "Zielen [RT]", "Mira [RT]", "Apuntar [RT]" } },
	{ "Use / Accept [A]", { "アクション／決定 [A]", "Action / Valider [A]", "Aktion / OK [A]", "Azione / Accetta [A]", "Acción / Aceptar [A]" } },
	{ "Use / Cancel [B]", { "アクション／キャンセル [B]", "Action / Annuler [B]", "Aktion / Abbruch [B]", "Azione / Annulla [B]", "Acción / Cancelar [B]" } },
	{ "Pause Menu [ST]", { "ポーズメニュー [ST]", "Menu pause [ST]", "Pausenmenü [ST]", "Menu pausa [ST]", "Menú de Pausa [ST]" } },
	{ "D-Pad Up [DU]", { "十字キー上 [DU]", "Croix haut [DU]", "Steuerkreuz oben [DU]", "Croce su [DU]", "Cruceta Arriba [DU]" } },
	{ "D-Pad Right [DR]", { "十字キー右 [DR]", "Croix droite [DR]", "Steuerkreuz rechts [DR]", "Croce destra [DR]", "Cruceta Derecha [DR]" } },
	{ "Prev Weapon [DL]", { "前の武器 [DL]", "Arme précédente [DL]", "Vorige Waffe [DL]", "Arma precedente [DL]", "Arma Anterior [DL]" } },
	{ "Radial Menu [DD]", { "ラジアルメニュー [DD]", "Menu radial [DD]", "Radialmenü [DD]", "Menu radiale [DD]", "Menú Radial [DD]" } },
	{ "Forward [CU]", { "前進 [CU]", "Avancer [CU]", "Vorwärts [CU]", "Avanti [CU]", "Adelante [CU]" } },
	{ "Backward [CD]", { "バック [CD]", "Reculer [CD]", "Rückwärts [CD]", "Indietro [CD]", "Atrás [CD]" } },
	{ "Strafe Right [CR]", { "右サイドステップ [CR]", "Pas à droite [CR]", "Seitwärts rechts [CR]", "Spostati a destra [CR]", "Paso Derecha [CR]" } },
	{ "Strafe Left [CL]", { "左サイドステップ [CL]", "Pas à gauche [CL]", "Seitwärts links [CL]", "Spostati a sinistra [CL]", "Paso Izquierda [CL]" } },
	{ "Reload [X]", { "リロード [X]", "Recharger [X]", "Nachladen [X]", "Ricarica [X]", "Recargar [X]" } },
	{ "Next Weapon [Y]", { "次の武器 [Y]", "Arme suivante [Y]", "Nächste Waffe [Y]", "Arma seguente [Y]", "Arma Siguiente [Y]" } },
	{ "Cycle Crouch [+]", { "しゃがみ切り替え [+]", "Accroupi alt. [+]", "Ducken wechseln [+]", "Accovacciati alt. [+]", "Agacharse Alt. [+]" } },
	{ "Half Crouch [+]", { "少ししゃがむ [+]", "Mi-accroupi [+]", "Halb ducken [+]", "Mezzo accovacciato [+]", "Medio Agachado [+]" } },
	{ "Full Crouch [+]", { "しゃがむ [+]", "Accroupi [+]", "Ducken [+]", "Accovacciato [+]", "Agachado [+]" } },
	{ "Walk [+]", { "歩く [+]", "Marcher [+]", "Gehen [+]", "Cammina [+]", "Andar [+]" } },
	{ "UI Accept [+]", { "メニュー決定 [+]", "Menu valider [+]", "Menü OK [+]", "Menu accetta [+]", "Menú Aceptar [+]" } },
	{ "UI Cancel [+]", { "メニューキャンセル [+]", "Menu annuler [+]", "Menü Abbruch [+]", "Menu annulla [+]", "Menú Cancelar [+]" } },
	{ "Fire", { "撃つ", "Tir", "Feuer", "Fuoco", "Disparar" } },
	{ "Fire Mode", { "武器モード", "Fonction arme", "Waffenfunktion", "Funzione arma", "Función Arma" } },
	{ "Aim Mode", { "照準", "Viser", "Zielen", "Mira", "Apuntar" } },
	{ "Use / Accept", { "アクション／決定", "Action / Valider", "Aktion / OK", "Azione / Accetta", "Acción / Aceptar" } },
	{ "Use / Cancel", { "アクション／キャンセル", "Action / Annuler", "Aktion / Abbruch", "Azione / Annulla", "Acción / Cancelar" } },
	{ "Pause Menu", { "ポーズメニュー", "Menu pause", "Pausenmenü", "Menu pausa", "Menú de Pausa" } },
	{ "D-Pad Up", { "十字キー上", "Croix haut", "Steuerkreuz oben", "Croce su", "Cruceta Arriba" } },
	{ "D-Pad Right", { "十字キー右", "Croix droite", "Steuerkreuz rechts", "Croce destra", "Cruceta Derecha" } },
	{ "Prev Weapon", { "前の武器", "Arme précédente", "Vorige Waffe", "Arma precedente", "Arma Anterior" } },
	{ "Radial Menu", { "ラジアルメニュー", "Menu radial", "Radialmenü", "Menu radiale", "Menú Radial" } },
	{ "Forward", { "前進", "Avancer", "Vorwärts", "Avanti", "Adelante" } },
	{ "Backward", { "バック", "Reculer", "Rückwärts", "Indietro", "Atrás" } },
	{ "Strafe Right", { "右サイドステップ", "Pas à droite", "Seitwärts rechts", "Spostati a destra", "Paso Derecha" } },
	{ "Strafe Left", { "左サイドステップ", "Pas à gauche", "Seitwärts links", "Spostati a sinistra", "Paso Izquierda" } },
	{ "Reload", { "リロード", "Recharger", "Nachladen", "Ricarica", "Recargar" } },
	{ "Reload [+]", { "リロード [+]", "Recharger [+]", "Nachladen [+]", "Ricarica [+]", "Recargar [+]" } },
	{ "Next Weapon", { "次の武器", "Arme suivante", "Nächste Waffe", "Arma seguente", "Arma Siguiente" } },
	{ "Next Weapon [+]", { "次の武器 [+]", "Arme suivante [+]", "Nächste Waffe [+]", "Arma seguente [+]", "Arma Siguiente [+]" } },
	{ "Cycle Crouch", { "しゃがみ切り替え", "Accroupi alt.", "Ducken wechseln", "Accovacciati alt.", "Agacharse Alt." } },
	{ "Half Crouch", { "少ししゃがむ", "Mi-accroupi", "Halb ducken", "Mezzo accovacciato", "Medio Agachado" } },
	{ "Full Crouch", { "しゃがむ", "Accroupi", "Ducken", "Accovacciato", "Agachado" } },
	{ "Walk", { "歩く", "Marcher", "Gehen", "Cammina", "Andar" } },
	{ "UI Accept", { "メニュー決定", "Menu valider", "Menü OK", "Menu accetta", "Menú Aceptar" } },
	{ "UI Cancel", { "メニューキャンセル", "Menu annuler", "Menü Abbruch", "Menu annulla", "Menú Cancelar" } },
	{ "Prev Weapon [+]", { "前の武器 [+]", "Arme précédente [+]", "Vorige Waffe [+]", "Arma precedente [+]", "Arma Anterior [+]" } },
	{ "Radial Menu [+]", { "ラジアルメニュー [+]", "Menu radial [+]", "Radialmenü [+]", "Menu radiale [+]", "Menú Radial [+]" } },
	{ "Fire Mode [+]", { "武器モード [+]", "Fonction arme [+]", "Waffenfunktion [+]", "Funzione arma [+]", "Función Arma [+]" } },
	{ "Look Up [LS]", { "上を見る [LS]", "Regarder en haut [LS]", "Nach oben sehen [LS]", "Guarda su [LS]", "Mirar Arriba [LS]" } },
	{ "Look Down [LS]", { "下を見る [LS]", "Regarder en bas [LS]", "Nach unten sehen [LS]", "Guarda giù [LS]", "Mirar Abajo [LS]" } },
	{ "Turn Left [LS]", { "左を向く [LS]", "Tourner à gauche [LS]", "Links drehen [LS]", "Gira a sinistra [LS]", "Girar Izquierda [LS]" } },
	{ "Turn Right [LS]", { "右を向く [LS]", "Tourner à droite [LS]", "Rechts drehen [LS]", "Gira a destra [LS]", "Girar Derecha [LS]" } },
	{ "Look Up", { "上を見る", "Regarder en haut", "Nach oben sehen", "Guarda su", "Mirar Arriba" } },
	{ "Look Down", { "下を見る", "Regarder en bas", "Nach unten sehen", "Guarda giù", "Mirar Abajo" } },
	{ "Turn Left", { "左を向く", "Tourner à gauche", "Links drehen", "Gira a sinistra", "Girar Izquierda" } },
	{ "Turn Right", { "右を向く", "Tourner à droite", "Rechts drehen", "Gira a destra", "Girar Derecha" } },
	{ "N64 Stick Up", { "Ｎ６４スティック上", "Stick N64 haut", "N64-Stick oben", "Stick N64 su", "Stick N64 Arriba" } },
	{ "N64 Stick Down", { "Ｎ６４スティック下", "Stick N64 bas", "N64-Stick unten", "Stick N64 giù", "Stick N64 Abajo" } },
	{ "N64 Stick Left", { "Ｎ６４スティック左", "Stick N64 gauche", "N64-Stick links", "Stick N64 sinistra", "Stick N64 Izquierda" } },
	{ "N64 Stick Right", { "Ｎ６４スティック右", "Stick N64 droite", "N64-Stick rechts", "Stick N64 destra", "Stick N64 Derecha" } },
	{ "Force Legacy Controls", { "クラシック操作を強制", "Forcer commandes classiques", "Klassische Steuerung erzwingen", "Forza comandi classici", "Forzar Controles Clásicos" } },
	{ "Reset to PC Defaults", { "ＰＣの標準に戻す", "Défauts PC", "PC-Standard", "Predefiniti PC", "Valores de PC" } },
	{ "Reset to Modern Defaults", { "モダンの標準に戻す", "Défauts modernes", "Moderner Standard", "Predefiniti moderni", "Valores Modernos" } },
	{ "Reset to N64 Defaults", { "Ｎ６４の標準に戻す", "Défauts N64", "N64-Standard", "Predefiniti N64", "Valores de N64" } },

	// Extended: Physics
	{ "Extended Physics Options", { "拡張物理設定", "Options physique", "Physik-Optionen", "Opzioni fisica", "Opciones de Física" } },
	{ "Preset", { "プリセット", "Présélection", "Voreinstellung", "Impostazione", "Predefinido" } },
	{ "Ragdolls", { "ラグドール", "Corps physiques", "Ragdolls", "Ragdoll", "Ragdolls" } },
	{ "Ragdoll Behaviors...", { "ラグドールの動き", "Comportement des corps...", "Ragdoll-Verhalten...", "Comportamento ragdoll...", "Comportamiento Ragdoll..." } },
	{ "Ragdoll Behaviors", { "ラグドールの動き", "Comportement des corps", "Ragdoll-Verhalten", "Comportamento ragdoll", "Comportamiento Ragdoll" } },
	{ "Ragdoll Interactions...", { "ラグドールの相互作用", "Interactions des corps...", "Ragdoll-Interaktion...", "Interazioni ragdoll...", "Interacción Ragdoll..." } },
	{ "Ragdoll Interactions", { "ラグドールの相互作用", "Interactions des corps", "Ragdoll-Interaktion", "Interazioni ragdoll", "Interacción Ragdoll" } },
	{ "Gravity...", { "重力", "Gravité...", "Schwerkraft...", "Gravità...", "Gravedad..." } },
	{ "Performance...", { "パフォーマンス", "Performances...", "Leistung...", "Prestazioni...", "Rendimiento..." } },
	{ "Debug...", { "デバッグ", "Débogage...", "Debug...", "Debug...", "Depuración..." } },
	{ "Animation Blend", { "アニメーションのブレンド", "Fondu d'animation", "Animationsübergang", "Fusione animazioni", "Mezcla de Animación" } },
	{ "Body Stiffness", { "体のかたさ", "Raideur des corps", "Körpersteifheit", "Rigidità corpo", "Rigidez del Cuerpo" } },
	{ "Stiffness Level Min", { "かたさ（最小）", "Raideur min.", "Steifheit min.", "Rigidità min.", "Rigidez Mín." } },
	{ "Stiffness Level Max", { "かたさ（最大）", "Raideur max.", "Steifheit max.", "Rigidità max.", "Rigidez Máx." } },
	{ "Stiffness Fade Time Min", { "かたさが抜ける時間（最小）", "Durée raideur min.", "Steifheitsdauer min.", "Durata rigidità min.", "Duración Rigidez Mín." } },
	{ "Stiffness Fade Time Max", { "かたさが抜ける時間（最大）", "Durée raideur max.", "Steifheitsdauer max.", "Durata rigidità max.", "Duración Rigidez Máx." } },
	{ "Reactions...", { "リアクション", "Réactions...", "Reaktionen...", "Reazioni...", "Reacciones..." } },
	{ "Reaction Options", { "リアクション設定", "Options réactions", "Reaktions-Optionen", "Opzioni reazioni", "Opciones de Reacción" } },
	{ "Reflex: Stumble", { "反射：よろめく", "Réflexe: trébucher", "Reflex: Stolpern", "Riflesso: inciampo", "Reflejo: Tropezar" } },
	{ "Reflex: Head Guard", { "反射：頭をかばう", "Réflexe: protéger tête", "Reflex: Kopfschutz", "Riflesso: proteggi testa", "Reflejo: Proteger Cabeza" } },
	{ "Wound Blood", { "ブラッドエフェクト", "Sang des blessures", "Wundblut", "Sangue delle ferite", "Sangre de heridas" } },
	{ "Reflex: Catch on Ledge", { "反射：ふちにつかまる", "Réflexe: se rattraper", "Reflex: Festhalten", "Riflesso: aggrapparsi", "Reflejo: Agarrarse" } },
	{ "Reflex Strength Min", { "反射の強さ（最小）", "Force réflexe min.", "Reflexstärke min.", "Forza riflesso min.", "Fuerza Reflejo Mín." } },
	{ "Reflex Strength Max", { "反射の強さ（最大）", "Force réflexe max.", "Reflexstärke max.", "Forza riflesso max.", "Fuerza Reflejo Máx." } },
	{ "Brace Fall Chance", { "受け身の確率", "Chance d'amortir chute", "Abfangchance", "Prob. attutire caduta", "Prob. Amortiguar Caída" } },
	{ "Clutch Wound Chance", { "キズを押さえる確率", "Chance de tenir blessure", "Wunde-halten-Chance", "Prob. tenere ferita", "Prob. Sujetar Herida" } },
	{ "Headshot: No Reaction", { "ヘッドショット：無反応", "Tête: sans réaction", "Kopftreffer: keine Reaktion", "Colpo testa: nessuna reazione", "Disparo Cabeza: Sin Reacción" } },
	{ "Headshot: Lifeless Drop", { "ヘッドショット：すぐ脱力", "Tête: chute inerte", "Kopftreffer: leblos", "Colpo testa: caduta inerte", "Disparo Cabeza: Caída Inerte" } },
	{ "Dismemberment...", { "部位切断", "Démembrement...", "Zerstückelung...", "Smembramento...", "Desmembramiento..." } },
	{ "Dismemberment Options", { "部位切断設定", "Options démembrement", "Zerstückelungs-Optionen", "Opzioni smembramento", "Opciones de Desmembramiento" } },
	{ "Dismemberment", { "部位切断", "Démembrement", "Zerstückelung", "Smembramento", "Desmembramiento" } },
	{ "Explosions Dismember", { "爆発で部位切断", "Explosions démembrent", "Explosionen zerstückeln", "Esplosioni smembrano", "Explosiones Desmiembran" } },
	{ "Torso Can Split", { "胴体も切断", "Torse séparable", "Torso teilbar", "Busto divisibile", "Torso Divisible" } },
	{ "Dismemberment Chance", { "部位切断の確率", "Chance de démembrement", "Zerstückelungschance", "Prob. smembramento", "Prob. Desmembramiento" } },
	{ "Damage Needed", { "必要なダメージ", "Dégâts requis", "Nötiger Schaden", "Danno necessario", "Daño Necesario" } },
	{ "Death Camera...", { "デスカメラ", "Caméra de mort...", "Todeskamera...", "Camera morte...", "Cámara de Muerte..." } },
	{ "Death Camera Options", { "デスカメラ設定", "Options caméra de mort", "Todeskamera-Optionen", "Opzioni camera morte", "Opciones Cámara de Muerte" } },
	{ "Immersive Death Camera", { "イマーシブ・デスカメラ", "Caméra de mort immersive", "Immersive Todeskamera", "Camera morte immersiva", "Cámara de Muerte Inmersiva" } },
	{ "Manual Skip", { "手動でスキップ", "Passer manuellement", "Manuell überspringen", "Salta a mano", "Saltar Manualmente" } },
	{ "Smoothing", { "スムージング", "Lissage", "Glättung", "Morbidezza", "Suavizado" } },
	{ "Characters Push Bodies", { "キャラクターが死体を押す", "Personnages poussent corps", "Figuren schieben Körper", "Personaggi spingono corpi", "Personajes Empujan Cuerpos" } },
	{ "Grab Bodies and Objects (Hold Use)", { "死体や物をつかむ（アクション長押し）", "Saisir corps et objets (maintenir Action)", "Körper und Objekte greifen (Aktion halten)", "Afferra corpi e oggetti (tieni Azione)", "Agarrar Cuerpos y Objetos (Mantener Acción)" } },
	{ "Held Bodies Stop Bullets", { "つかんだ死体で弾を防ぐ", "Corps tenus arrêtent balles", "Gehaltene Körper stoppen Kugeln", "Corpi tenuti fermano proiettili", "Cuerpos Agarrados Paran Balas" } },
	{ "Hard Impacts Kill Knockouts", { "強い衝撃で気絶者が死ぬ", "Chocs violents tuent les assommés", "Harte Aufpralle töten Bewusstlose", "Urti violenti uccidono gli storditi", "Golpes Fuertes Matan Noqueados" } },
	{ "Guards React to Bodies", { "ガードが死体に反応", "Gardes voient les corps", "Wachen reagieren auf Körper", "Guardie notano i corpi", "Guardias Ven los Cuerpos" } },
	{ "Push Strength", { "押す強さ", "Force de poussée", "Schubkraft", "Forza spinta", "Fuerza de Empuje" } },
	{ "Grab Strength", { "つかむ強さ", "Force de prise", "Griffkraft", "Forza presa", "Fuerza de Agarre" } },
	{ "Physics Performance", { "物理パフォーマンス", "Performances physique", "Physik-Leistung", "Prestazioni fisica", "Rendimiento de Física" } },
	{ "Singleplayer / Co-Op", { "ソロ／協力ミッション", "Solo / Coopératif", "Solo / Teamwork", "Individuale / Collaborazione", "Un Jugador / Co-Operativo" } },
	{ "Max Bodies", { "死体の最大数", "Corps max.", "Max. Körper", "Corpi max.", "Cuerpos Máx." } },
	{ "Max Active Bodies", { "動く死体の最大数", "Corps actifs max.", "Max. aktive Körper", "Corpi attivi max.", "Cuerpos Activos Máx." } },
	{ "Resting Bodies Turn Solid", { "止まった死体に当たり判定", "Corps immobiles solides", "Ruhende Körper fest", "Corpi fermi solidi", "Cuerpos Quietos Sólidos" } },
	{ "Physics Debug", { "物理デバッグ", "Débogage physique", "Physik-Debug", "Debug fisica", "Depuración de Física" } },
	{ "H Key Spawns Dummy", { "Ｈキーでダミーを出す", "Touche H: mannequin", "H-Taste: Dummy", "Tasto H: manichino", "Tecla H: Maniquí" } },
	{ "Player Collision (Experimental)", { "プレイヤーの当たり判定（試験中）", "Collision joueur (test)", "Spielerkollision (Test)", "Collisione giocatore (prova)", "Colisión Jugador (Prueba)" } },
	{ "Accurate", { "正確", "Précise", "Genau", "Precisa", "Precisa" } },
	{ "Collision View", { "当たり判定の表示", "Voir les collisions", "Kollisionsansicht", "Vista collisioni", "Ver Colisiones" } },
	{ "Drawn Surfaces", { "見える面", "Surfaces visibles", "Sichtbare Flächen", "Superfici visibili", "Superficies Visibles" } },
	{ "Ragdoll Shapes", { "ラグドールの当たり判定", "Formes des corps", "Ragdoll-Formen", "Forme ragdoll", "Formas Ragdoll" } },
	{ "X-Ray", { "透視", "Rayons X", "Röntgen", "Raggi X", "Rayos X" } },
	{ "Game Collision", { "ゲームの当たり判定", "Collisions du jeu", "Spielkollision", "Collisioni gioco", "Colisiones del Juego" } },

	// Extended: Physics: Gravity
	{ "Gravity", { "重力", "Gravité", "Schwerkraft", "Gravità", "Gravedad" } },
	{ "Player Gravity", { "プレイヤーの重力", "Gravité joueurs", "Spieler-Schwerkraft", "Gravità giocatori", "Gravedad Jugadores" } },
	{ "Ragdolls, items, casings and debris.", { "ラグドール、アイテム、破片など", "Corps, objets, douilles, débris.", "Ragdolls, Items, Hülsen, Trümmer.", "Ragdoll, strumenti, bossoli, detriti.", "Ragdolls, objetos, casquillos, restos." } },
	{ "Players, guards and simulants falling.", { "プレイヤー、ガード、シミュラントの落下", "Chute joueurs, gardes, Simulants.", "Fall von Spielern, Wachen, Simulanten.", "Cadute giocatori, guardie, replicanti.", "Caída de jugadores, guardias, Simulantes." } },
	{ "Thrown and fired objects keep the original.", { "投げた物と撃った物はオリジナルのまま", "Objets lancés et tirés: comme l'original.", "Geworfenes und Geschossenes: wie im Original.", "Oggetti lanciati e sparati: come l'originale.", "Lanzados y disparados: como el original." } },
	{ "%d% (Original)", { "%d%（オリジナル）", "%d% (origine)", "%d% (Original)", "%d% (originale)", "%d% (Original)" } },
	{ "%d% (None)", { "%d%（無し）", "%d% (aucune)", "%d% (keine)", "%d% (nessuna)", "%d% (Ninguna)" } },
	{ "%d% (Inverted)", { "%d%（反転）", "%d% (inversée)", "%d% (umgekehrt)", "%d% (invertita)", "%d% (Invertida)" } },

	// Extended: Mods
	{ "Enable %s Content", { "%sのコンテンツを使う", "Contenu %s", "Inhalte von %s", "Contenuti di %s", "Contenido de %s" } },
	{ "Rare Weapon Names", { "Ｒａｒｅの武器名", "Noms d'armes Rare", "Rare-Waffennamen", "Nomi armi Rare", "Nombres de Armas de Rare" } },
	{ "Enable All in One", { "All in Oneを使う", "Activer All in One", "All in One aktivieren", "Attiva All in One", "Activar All in One" } },
	{ "Restart the game to apply", { "再起動すると反映されます", "Redémarrez le jeu pour appliquer", "Neustart zum Übernehmen", "Riavvia il gioco per applicare", "Reinicia el juego para aplicar" } },
	{ "Install these mods to use their content.", { "これらのＭＯＤをインストールして下さい", "Installez ces mods pour leur contenu.", "Installiere diese Mods für ihre Inhalte.", "Installa questi mod per i contenuti.", "Instala estos mods para su contenido." } },
};

#define MODJPN_HASHSIZE 1024 // a power of 2, more than twice the texts

static s16 g_ModJpnHash[MODJPN_HASHSIZE]; // index + 1 of a text without %d or %s; 0: none
static s16 g_ModJpnPatterns[64];          // the texts with %d or %s
static s32 g_ModJpnNumPatterns = 0;
static bool g_ModJpnReady = false;

// A text's hash, without a newline at its end
static u32 modjpnHash(const char *s, s32 len)
{
	u32 h = 2166136261u;

	for (s32 i = 0; i < len; i++) {
		h = (h ^ (u8) s[i]) * 16777619u;
	}

	return h;
}

static void modjpnInit(void)
{
	s32 i;

	for (i = 0; i < (s32) ARRAYCOUNT(g_ModJpnTexts); i++) {
		const char *en = g_ModJpnTexts[i].en;

		if (strstr(en, "%d") || strstr(en, "%s")) {
			if (g_ModJpnNumPatterns < (s32) ARRAYCOUNT(g_ModJpnPatterns)) {
				g_ModJpnPatterns[g_ModJpnNumPatterns++] = i;
			}
			continue;
		}

		u32 slot = modjpnHash(en, strlen(en)) & (MODJPN_HASHSIZE - 1);

		while (g_ModJpnHash[slot]) {
			slot = (slot + 1) & (MODJPN_HASHSIZE - 1);
		}

		g_ModJpnHash[slot] = i + 1;
	}

	g_ModJpnReady = true;
}

// The game's code of a Unicode character; 0: the font doesn't have it
static u16 modjpnCode(u32 cp)
{
	s32 lo = 0;
	s32 hi = g_ModJpnNumChars - 1;

	while (lo <= hi) {
		s32 mid = (lo + hi) / 2;

		if (g_ModJpnChars[mid].codepoint == cp) {
			return g_ModJpnChars[mid].code;
		}

		if (g_ModJpnChars[mid].codepoint < cp) {
			lo = mid + 1;
		} else {
			hi = mid - 1;
		}
	}

	return 0;
}

// The accented letters the PAL fonts have (one byte each: Latin-1)
static bool modjpnHasLatin1(u32 cp)
{
	static const char *letters = "ÄÁÀÉÈÍÌÖÓÒÜÚÙäáàâêéëèìïíîôöóòùüúûÑñçß¿¡°ª";
	const u8 *s = (const u8 *) letters;

	while (*s) {
		const u32 c = ((s[0] & 0x1f) << 6) | (s[1] & 0x3f);

		if (c == cp) {
			return true;
		}

		s += 2;
	}

	return false;
}

// UTF-8 to the game's encoding for the language, into dst (dstsize with its terminator):
// its length, or -1 for a character the game's font doesn't have (bad is that character)
static s32 modjpnEncode(s32 lang, const char *src, s32 srclen, char *dst, s32 dstsize, u32 *bad)
{
	const u8 *s = (const u8 *) src;
	const u8 *end = s + srclen;
	s32 len = 0;

	while (s < end && *s) {
		u32 cp;

		if (*s < 0x80) {
			cp = *s++;
		} else if ((*s & 0xe0) == 0xc0 && s + 1 < end) {
			cp = ((s[0] & 0x1f) << 6) | (s[1] & 0x3f);
			s += 2;
		} else if ((*s & 0xf0) == 0xe0 && s + 2 < end) {
			cp = ((s[0] & 0x0f) << 12) | ((s[1] & 0x3f) << 6) | (s[2] & 0x3f);
			s += 3;
		} else {
			*bad = *s;
			return -1;
		}

		if (cp < 0x80 || (lang != MODJPN_JP && modjpnHasLatin1(cp))) {
			if (len + 1 >= dstsize) {
				break;
			}
			dst[len++] = (char) cp;
		} else if (lang != MODJPN_JP) {
			*bad = cp;
			return -1;
		} else {
			u16 code = modjpnCode(cp);

			if (code == 0) {
				*bad = cp;
				return -1;
			}

			if (len + 2 >= dstsize) {
				break;
			}

			dst[len++] = (char) (code >> 8);
			dst[len++] = (char) (code & 0xff);
		}
	}

	dst[len] = '\0';

	return len;
}

// A text in the language, in the game's encoding (without a newline at the end), once
static const char *modjpnEncoded(struct modjpntext *t, s32 lang)
{
	if (!t->encoded[lang] && !t->failed[lang]) {
		char buffer[512];
		u32 bad = 0;
		s32 len = t->tr[lang] ? modjpnEncode(lang, t->tr[lang], strlen(t->tr[lang]), buffer, sizeof(buffer), &bad) : -1;

		if (len < 0) {
			sysLogPrintf(LOG_WARNING, "JPNTEXT: \"%s\" (language %d): the font has no character U+%04X: it stays in English", t->en, lang, bad);
			t->failed[lang] = true;
		} else {
			t->encoded[lang] = malloc(len + 1);

			if (t->encoded[lang]) {
				memcpy(t->encoded[lang], buffer, len + 1);
			} else {
				t->failed[lang] = true;
			}
		}
	}

	return t->encoded[lang];
}

// The texts made for patterns and newlines: a few at a time (a menu measures and
// draws its texts one after another)
static char *modjpnNextBuffer(void)
{
	static char buffers[32][512];
	static s32 next = 0;

	next = (next + 1) % ARRAYCOUNT(buffers);

	return buffers[next];
}

// Japanese (the game's encoding, or NULL) + a newline if the text had one
static char *modjpnWithNewline(const char *jp, bool newline)
{
	char *out;
	s32 len;

	if (!jp) {
		return NULL;
	}

	if (!newline) {
		return (char *) jp;
	}

	out = modjpnNextBuffer();
	len = strlen(jp);

	if (len > 510) {
		len = 510;
	}

	memcpy(out, jp, len);
	out[len] = '\n';
	out[len + 1] = '\0';

	return out;
}

/**
 * Matches text[t..len) with a pattern: %d a number (digits, maybe a minus
 * first), %s any text (as short as fits). caps gets each part's start and
 * length in text, in order; *numfound counts them.
 */
static bool modjpnMatch(const char *pat, const char *text, s32 t, s32 len, s32 caps[][2], s32 numcaps, s32 *numfound)
{
	while (*pat) {
		if (pat[0] == '%' && pat[1] == 'd') {
			s32 start = t;

			if (t < len && text[t] == '-') {
				t++;
			}

			if (t >= len || text[t] < '0' || text[t] > '9' || *numfound >= numcaps) {
				return false;
			}

			while (t < len && text[t] >= '0' && text[t] <= '9') {
				t++;
			}

			caps[*numfound][0] = start;
			caps[*numfound][1] = t - start;
			(*numfound)++;
			pat += 2;
			continue;
		}

		if (pat[0] == '%' && pat[1] == 's') {
			const s32 found = *numfound;

			if (found >= numcaps) {
				return false;
			}

			for (s32 end = t + 1; end <= len; end++) {
				*numfound = found + 1;
				caps[found][0] = t;
				caps[found][1] = end - t;

				if (modjpnMatch(pat + 2, text, end, len, caps, numcaps, numfound)) {
					return true;
				}
			}

			*numfound = found;
			return false;
		}

		if (t >= len || text[t] != *pat) {
			return false;
		}

		pat++;
		t++;
	}

	return t == len;
}

// A pattern's Japanese with the text's numbers and names put in, in the game's encoding
static char *modjpnFromPattern(struct modjpntext *t, s32 lang, const char *text, s32 caps[][2], s32 numcaps, bool newline)
{
	char utf8[512];
	s32 len = 0;
	s32 cap = 0;
	char *out;
	u32 bad = 0;

	for (const char *p = t->tr[lang]; *p && len < 500; p++) {
		if (p[0] == '%' && (p[1] == 'd' || p[1] == 'D' || p[1] == 's') && cap < numcaps) {
			const char *part = text + caps[cap][0];
			s32 partlen = caps[cap][1];

			for (s32 i = 0; i < partlen && len < 500; i++) {
				if (p[1] == 'D' && part[i] >= '0' && part[i] <= '9') {
					// Full-width: U+FF10 onwards
					u32 cp = 0xff10 + (part[i] - '0');
					utf8[len++] = (char) (0xe0 | (cp >> 12));
					utf8[len++] = (char) (0x80 | ((cp >> 6) & 0x3f));
					utf8[len++] = (char) (0x80 | (cp & 0x3f));
				} else {
					utf8[len++] = part[i];
				}
			}

			cap++;
			p++;
			continue;
		}

		utf8[len++] = *p;
	}

	if (newline && len < 511) {
		utf8[len++] = '\n';
	}

	utf8[len] = '\0';

	out = modjpnNextBuffer();

	if (modjpnEncode(lang, utf8, len, out, 512, &bad) < 0) {
		if (!t->failed[lang]) {
			sysLogPrintf(LOG_WARNING, "JPNTEXT: \"%s\" (language %d): the font has no character U+%04X: it stays in English", t->en, lang, bad);
			t->failed[lang] = true;
		}
		return NULL;
	}

	return out;
}

#ifdef MODLANG
/**
 * English (UK): the port's own texts (and any other the game shows in US
 * spelling) in UK spelling, word by word ("Color" -> "Colour", "RANDOMIZE" ->
 * "RANDOMISE"). "Meter" stays: the port's are gauges.
 */
static const char *const g_ModJpnUsUk[][2] = {
	{ "color", "colour" }, { "colors", "colours" }, { "colored", "coloured" }, { "colorful", "colourful" },
	{ "behavior", "behaviour" }, { "behaviors", "behaviours" },
	{ "randomize", "randomise" }, { "randomized", "randomised" }, { "randomizes", "randomises" },
	{ "center", "centre" }, { "centered", "centred" }, { "centers", "centres" },
	{ "armor", "armour" }, { "armored", "armoured" },
	{ "defense", "defence" }, { "offense", "offence" },
	{ "gray", "grey" }, { "favorite", "favourite" }, { "favorites", "favourites" },
	{ "honor", "honour" }, { "humor", "humour" }, { "neighbor", "neighbour" }, { "vapor", "vapour" },
	{ "customize", "customise" }, { "customized", "customised" },
	{ "optimize", "optimise" }, { "optimized", "optimised" }, { "optimization", "optimisation" },
	{ "minimize", "minimise" }, { "maximize", "maximise" }, { "normalize", "normalise" },
	{ "synchronize", "synchronise" }, { "synchronized", "synchronised" },
	{ "initialize", "initialise" }, { "personalize", "personalise" }, { "personalized", "personalised" },
	{ "stabilize", "stabilise" }, { "visualize", "visualise" }, { "recognize", "recognise" },
	{ "organize", "organise" }, { "analyze", "analyse" }, { "realize", "realise" },
	{ "theater", "theatre" }, { "fiber", "fibre" }, { "liter", "litre" },
	{ "license", "licence" },
};

static char *modjpnUkSpelling(char *text)
{
	static char buffers[16][2048];
	static s32 next = 0;
	char *out = NULL;
	s32 outlen = 0;
	s32 copied = 0; // text copied to out so far
	s32 i = 0;

	if (!text) {
		return text;
	}

	while (text[i]) {
		s32 start;
		s32 len;
		s32 w;

		if (!((text[i] >= 'a' && text[i] <= 'z') || (text[i] >= 'A' && text[i] <= 'Z'))) {
			i++;
			continue;
		}

		start = i;

		while ((text[i] >= 'a' && text[i] <= 'z') || (text[i] >= 'A' && text[i] <= 'Z')) {
			i++;
		}

		len = i - start;

		for (w = 0; w < ARRAYCOUNT(g_ModJpnUsUk); w++) {
			const char *us = g_ModJpnUsUk[w][0];
			s32 k;

			if ((s32) strlen(us) != len) {
				continue;
			}

			for (k = 0; k < len; k++) {
				char c = text[start + k];

				if (c >= 'A' && c <= 'Z') {
					c += 'a' - 'A';
				}

				if (c != us[k]) {
					break;
				}
			}

			if (k == len) {
				break;
			}
		}

		if (w < ARRAYCOUNT(g_ModJpnUsUk)) {
			const char *uk = g_ModJpnUsUk[w][1];
			const s32 uklen = strlen(uk);
			const bool allcaps = len > 1 && text[start] >= 'A' && text[start] <= 'Z' && text[start + 1] >= 'A' && text[start + 1] <= 'Z';
			const bool firstcap = text[start] >= 'A' && text[start] <= 'Z';

			if (!out) {
				out = buffers[next];
				next = (next + 1) % ARRAYCOUNT(buffers);
			}

			if (outlen + (start - copied) + uklen + 1 >= (s32) sizeof(buffers[0])) {
				return text; // (too long: as it is)
			}

			memcpy(out + outlen, text + copied, start - copied);
			outlen += start - copied;

			for (s32 k = 0; k < uklen; k++) {
				char c = uk[k];

				if (allcaps || (firstcap && k == 0)) {
					c -= 'a' - 'A';
				}

				out[outlen++] = c;
			}

			copied = i;
		}
	}

	if (!out) {
		return text;
	}

	if (outlen + (i - copied) + 1 >= (s32) sizeof(buffers[0])) {
		return text;
	}

	memcpy(out + outlen, text + copied, i - copied);
	outlen += i - copied;
	out[outlen] = '\0';

	return out;
}
#endif

static char *modjpnTextFull(char *text)
{
	s32 len;
	bool newline;
	u32 slot;
	char *jp;
	s32 lang = -1;

	if (!text || !text[0]) {
		return text;
	}

	if (g_Jpn) {
		lang = MODJPN_JP;
	}
#ifdef MODLANG
	else if (modlangGetLanguage() == MODLANG_GB) {
		return modjpnUkSpelling(text);
	}
	else if (modlangGetLanguage() != MODLANG_EN) {
		lang = modlangGetLanguage(); // (MODLANG_FR = 1... as the columns)
	}
#endif

	if (lang < 0) {
		return text;
	}

	// The game's own text in the language already, or nothing to look up
	for (len = 0; text[len]; len++) {
		if ((u8) text[len] >= 0x80) {
			return text;
		}
	}

	if (!g_ModJpnReady) {
		modjpnInit();
	}

	newline = text[len - 1] == '\n';

	if (newline) {
		len--;
	}

	if (len == 0) {
		return text;
	}

	slot = modjpnHash(text, len) & (MODJPN_HASHSIZE - 1);

	while (g_ModJpnHash[slot]) {
		struct modjpntext *t = &g_ModJpnTexts[g_ModJpnHash[slot] - 1];

		if (strncmp(t->en, text, len) == 0 && t->en[len] == '\0') {
			jp = modjpnWithNewline(modjpnEncoded(t, lang), newline);
			return jp ? jp : text;
		}

		slot = (slot + 1) & (MODJPN_HASHSIZE - 1);
	}

	for (s32 i = 0; i < g_ModJpnNumPatterns; i++) {
		struct modjpntext *t = &g_ModJpnTexts[g_ModJpnPatterns[i]];
		s32 caps[4][2];
		s32 numfound = 0;

		if (t->en[0] != '%' && t->en[0] != text[0]) {
			continue;
		}

		if (modjpnMatch(t->en, text, 0, len, caps, ARRAYCOUNT(caps), &numfound)) {
			jp = modjpnFromPattern(t, lang, text, caps, numfound, newline);
			return jp ? jp : text;
		}
	}

	return text;
}

#ifdef MODLANG
/**
 * Shorter texts while more than one player's menu is on screen (the Combat
 * Simulator's setup with others joined, split screen: narrower dialogs), so a
 * label doesn't run into its checkbox or value: by the text in the language
 * (the port's own or the PAL version's), UTF-8 here.
 */
struct modjpnshort {
	s32 lang; // MODLANG_*
	const char *full;
	const char *shorttext;
	char *encfull;  // the game's encoding, once needed
	char *encshort;
	bool tried;
};

static struct modjpnshort g_ModJpnShorts[] = {
	{ MODLANG_ES, "Empezar con Escudo", "Empezar con Esc." },
	{ MODLANG_ES, "Jugadores Fuera del Radar", "Jug. Fuera Radar" },
	{ MODLANG_ES, "Reaparición Automática", "Reaparición Auto." },
	{ MODLANG_ES, "Ascensores Automáticos", "Ascensores Auto." },
	{ MODLANG_ES, "Simulantes Explosivos", "Sims. Explosivos" },
	{ MODLANG_ES, "Reaparición de Objetos", "Reaparición de Obj." },
	{ MODLANG_ES, "Reaparición de Potenciadores", "Reaparición de Potenc." },
	{ MODLANG_ES, "Sonido de Reaparición", "Sonido de Reaparic." },
	{ MODLANG_ES, "Objetos persistentes", "Obj. persistentes" },
	{ MODLANG_ES, "Movimiento Rápido", "Mov. Rápido" },
	{ MODLANG_ES, "Melodías de la Arena", "Melodías de Arena" },
	{ MODLANG_ES, "Sin Música de Muerte", "Sin Mús. de Muerte" },
	{ MODLANG_ES, "Munición en Pantalla", "Munición en Pant." },
	{ MODLANG_FR, "Départ avec bouclier", "Départ av. bouclier" },
	{ MODLANG_FR, "Corps à corps classique", "Mêlée classique" },
	{ MODLANG_FR, "Armes classiques", "Armes class." },
	{ MODLANG_FR, "Réapparition des objets", "Réapparition objets" },
	{ MODLANG_FR, "Réapparition des bonus", "Réapparition bonus" },
	{ MODLANG_FR, "Mouvement rapide", "Mouv. rapide" },
	{ MODLANG_FR, "Régler les Simulants...", "Régler Simulants..." },
	{ MODLANG_FR, "Corps au hasard", "Corps aléat." },
	{ MODLANG_FR, "Sans musique de mort", "Sans musique mort" },
	{ MODLANG_FR, "Humains vs Simulants", "Humains vs Sims" },
	{ MODLANG_FR, "Duos Humain-Simulant", "Duos Humain-Sim" },
	{ MODLANG_DE, "Keine Betäubungsunschärfe", "Keine Unschärfe" },
	{ MODLANG_DE, "Aufzüge automatisch", "Aufzüge auto." },
	{ MODLANG_DE, "Spieler nicht auf Radar", "Spieler o. Radar" },
	{ MODLANG_DE, "Explosive Simulanten", "Explosive Sims" },
	{ MODLANG_DE, "Klassischer Nahkampf", "Klass. Nahkampf" },
	{ MODLANG_DE, "Klassische Waffen", "Klass. Waffen" },
	{ MODLANG_DE, "Power-up-Wiederkehr", "Power-up-Wiederk." },
	{ MODLANG_DE, "Teamspieler verletzbar", "Team verletzbar" },
	{ MODLANG_DE, "Simulanten einstellen...", "Sims einstellen..." },
	{ MODLANG_DE, "Einstellungen verwalten", "Einst. verwalten" },
	{ MODLANG_IT, "Carica/Imposta giochi", "Carica/Imp. giochi" },
	{ MODLANG_IT, "Ricomparsa strumenti", "Ricomparsa strum." },
	{ MODLANG_IT, "No sfocatura sedativo", "No sfocatura" },
	{ MODLANG_IT, "Giocatori non sul radar", "Gioc. non sul radar" },
	{ MODLANG_IT, "Ricomparsa potenziamenti", "Ricomparsa potenz." },
	{ MODLANG_IT, "Modalità comandi", "Mod. comandi" },
	{ MODLANG_IT, "Rinascita automatica", "Rinascita auto." },
	{ MODLANG_IT, "Ascensori automatici", "Ascensori auto." },
	// Japanese (MODJPN_JP: the JPN version's text, g_Jpn)
	{ MODJPN_JP, "シールド装備で開始", "シールドで開始" },
	{ MODJPN_JP, "鎮静剤のぼかし無効", "鎮静剤ぼかし無効" },
	{ MODJPN_JP, "人のレーダー表示無効", "人のレーダー無効" },
	{ MODJPN_JP, "クラシックウェポン", "クラシック武器" },
	{ MODJPN_JP, "やられた時の曲無し", "死亡時の曲無し" },
};

static char *modjpnShortText(char *text, s32 lang)
{
	s32 len;
	bool newline;

	if (!text || !text[0]) {
		return text;
	}

	len = strlen(text);
	newline = text[len - 1] == '\n';

	if (newline) {
		len--;
	}

	for (s32 i = 0; i < (s32) ARRAYCOUNT(g_ModJpnShorts); i++) {
		struct modjpnshort *sh = &g_ModJpnShorts[i];

		if (sh->lang != lang) {
			continue;
		}

		if (!sh->tried) {
			char buffer[128];
			u32 bad = 0;
			s32 n;

			sh->tried = true;

			if ((n = modjpnEncode(lang, sh->full, strlen(sh->full), buffer, sizeof(buffer), &bad)) >= 0) {
				sh->encfull = sysMemAlloc(n + 1);

				if (sh->encfull) {
					memcpy(sh->encfull, buffer, n + 1);
				}
			}

			if ((n = modjpnEncode(lang, sh->shorttext, strlen(sh->shorttext), buffer, sizeof(buffer), &bad)) >= 0) {
				sh->encshort = sysMemAlloc(n + 1);

				if (sh->encshort) {
					memcpy(sh->encshort, buffer, n + 1);
				}
			}
		}

		if (sh->encfull && sh->encshort && (s32) strlen(sh->encfull) == len && strncmp(sh->encfull, text, len) == 0) {
			return modjpnWithNewline(sh->encshort, newline);
		}
	}

	return text;
}
#endif

char *modjpnText(char *text)
{
	char *result = modjpnTextFull(text);

#ifdef MODLANG
	{
		extern bool mpMenuIsShared(void);
		const s32 lang = modlangGetLanguage();

		if (!g_Jpn && lang >= MODLANG_FR && lang <= MODLANG_ES && mpMenuIsShared()) {
			result = modjpnShortText(result, lang);
		} else if (g_Jpn && mpMenuIsShared()) {
			result = modjpnShortText(result, MODJPN_JP);
		}
	}
#endif

	return result;
}

char *modjpnTextAs(char *text, const char *key)
{
	char *result;
	s32 len;

	if (!text || !text[0]) {
		return text;
	}

	result = modjpnTextFull((char *) key);

	if (result == key) {
		return text; // (English: the text itself)
	}

	len = strlen(text);

	return modjpnWithNewline(result, text[len - 1] == '\n' && result[strlen(result) - 1] != '\n');
}
