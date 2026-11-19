'use strict';

// UI languages. The key is the English text; each entry gives [German, French].
// Missing entries fall back to English. {name} placeholders are filled by t(key, vars).
// Step badges (IN / OUT / CHANGE / NOTE) and ON / OFF stay English on purpose.
// The language is chosen per device (Setup › Language) and defaults to the browser language.

const LANGS = [['en', 'English'], ['de', 'Deutsch'], ['fr', 'Français']];

const TR = {
  // Top bar / tabs
  'Mode': ['Modus', 'Mode'],
  'Show': ['Show', 'Show'],
  'Follow': ['Verfolger', 'Poursuite'],
  'Edit': ['Bearbeiten', 'Édition'],
  'Setup': ['Setup', 'Réglages'],
  'Connecting…': ['Verbinde…', 'Connexion…'],
  'Bridge offline': ['Bridge offline', 'Bridge hors ligne'],
  'Eos online': ['Eos online', 'Eos en ligne'],
  'Connecting to Eos…': ['Verbinde mit Eos…', 'Connexion à Eos…'],
  'Set the console IP in Setup': ['Pult-IP im Setup eintragen', 'Indiquer l’IP de la console dans Réglages'],
  'Loading {what} failed: {err}': ['Laden ({what}) fehlgeschlagen: {err}', 'Échec du chargement ({what}) : {err}'],

  // Show
  'Cue List {n}': ['Cueliste {n}', 'Liste de cues {n}'],
  '{n} cues': ['{n} Cues', '{n} cues'],
  'Follow cues': ['Verfolger-Schritte', 'Étapes poursuites'],
  'Loading cues…': ['Lade Cues…', 'Chargement des cues…'],
  'No cues in this list.': ['Keine Cues in dieser Liste.', 'Aucune cue dans cette liste.'],
  'Waiting for Eos…': ['Warte auf Eos…', 'En attente d’Eos…'],
  'Follow spots with notes': ['Verfolger mit Schritten', 'Poursuites avec étapes'],
  'Next': ['Nächste', 'Suivante'],
  'Channels': ['Kanäle', 'Circuits'],
  'no sACN': ['kein sACN', 'pas de sACN'],
  'Follow active cue': ['Aktiver Cue folgen', 'Suivre la cue active'],

  // Follow
  'Follow spot': ['Verfolger', 'Poursuite'],
  'Keep screen on': ['Bildschirm anlassen', 'Garder l’écran allumé'],
  'Screen stays on ✓': ['Bildschirm bleibt an ✓', 'Écran reste allumé ✓'],
  'Overview – all spots': ['Übersicht – alle Verfolger', 'Vue d’ensemble – toutes les poursuites'],
  'No action in this cue': ['Keine Aktion in diesem Cue', 'Aucune action dans cette cue'],
  'Standby': ['Standby', 'En attente'],
  'Cue': ['Cue', 'Cue'],
  'No action for {spot} in this cue.': ['Keine Aktion für {spot} in diesem Cue.', 'Aucune action pour {spot} dans cette cue.'],
  'No action for {spot} in this cue – spot stays {state}.': ['Keine Aktion für {spot} in diesem Cue – bleibt {state}.', 'Aucune action pour {spot} dans cette cue – reste {state}.'],
  'No steps for {spot} yet – write them in Edit.': ['Noch keine Schritte für {spot} – unter „Bearbeiten“ eintragen.', 'Pas encore d’étapes pour {spot} – à saisir dans Édition.'],
  'Not in this cue list': ['Nicht in dieser Cueliste', 'Pas dans cette liste de cues'],
  'Active cue': ['Aktiver Cue', 'Cue active'],
  'Back': ['Zurück', 'Retour'],
  'Next step': ['Nächster Schritt', 'Étape suivante'],
  'Now': ['Jetzt', 'En cours'],
  'This browser cannot keep the screen on – change the auto-lock setting instead.': ['Dieser Browser kann den Bildschirm nicht anlassen – stattdessen die automatische Sperre ändern.', 'Ce navigateur ne peut pas garder l’écran allumé – modifiez plutôt le verrouillage automatique.'],

  // Edit
  'No cues loaded yet.': ['Noch keine Cues geladen.', 'Aucune cue chargée.'],
  'Notes for cues not in this list': ['Schritte für Cues außerhalb dieser Liste', 'Étapes pour des cues hors de cette liste'],
  'Select a cue on the left.': ['Links einen Cue wählen.', 'Choisissez une cue à gauche.'],
  'Drag onto a cue on the left to move all these steps': ['Auf einen Cue links ziehen, um alle diese Schritte zu verschieben', 'Glisser sur une cue à gauche pour déplacer toutes ces étapes'],
  'Drag onto a cue on the left to move this step': ['Auf einen Cue links ziehen, um diesen Schritt zu verschieben', 'Glisser sur une cue à gauche pour déplacer cette étape'],
  'Action': ['Aktion', 'Action'],
  'Target / actor': ['Ziel / Darsteller', 'Cible / comédien'],
  'Size': ['Größe', 'Taille'],
  'Color / frame': ['Farbe / Filter', 'Couleur / gélatine'],
  'Intensity': ['Intensität', 'Intensité'],
  'Note': ['Notiz', 'Note'],
  'Actor': ['Darsteller', 'Comédien'],
  'Color': ['Farbe', 'Couleur'],
  'Close': ['Schließen', 'Fermer'],
  'Up': ['Up', 'Montée'],
  'Down': ['Down', 'Descente'],
  'Delay': ['Verzögerung', 'Retard'],
  'Follow time': ['Follow', 'Follow'],
  'Hang': ['Hang', 'Hang'],
  'Mark': ['Mark', 'Mark'],
  'Block': ['Block', 'Block'],
  'Scene': ['Szene', 'Scène'],
  'Eos notes': ['Eos-Notizen', 'Notes Eos'],
  'Other spots': ['Andere Verfolger', 'Autres poursuites'],
  'from cue {cue}': ['aus Cue {cue}', 'depuis cue {cue}'],
  'What changes…': ['Was ändert sich…', 'Ce qui change…'],
  'Remove': ['Entfernen', 'Retirer'],
  'Move step to another cue': ['Schritt in anderen Cue verschieben', 'Déplacer l’étape vers une autre cue'],
  'Move to another cue': ['In anderen Cue verschieben', 'Déplacer vers une autre cue'],
  'Move step up': ['Schritt nach oben', 'Monter l’étape'],
  'Move step down': ['Schritt nach unten', 'Descendre l’étape'],
  'Delete step': ['Schritt löschen', 'Supprimer l’étape'],
  'No steps for {spot} in this cue yet.': ['Noch keine Schritte für {spot} in diesem Cue.', 'Pas encore d’étapes pour {spot} dans cette cue.'],
  'Save': ['Speichern', 'Enregistrer'],
  'Revert': ['Verwerfen', 'Annuler les modifications'],
  'Move all to…': ['Alle verschieben nach…', 'Tout déplacer vers…'],
  'Unsaved changes – saved automatically when you switch cue or spot': ['Nicht gespeichert – wird beim Wechsel von Cue oder Verfolger automatisch gespeichert', 'Modifications non enregistrées – enregistrées automatiquement au changement de cue ou de poursuite'],
  'not in list': ['nicht in Liste', 'hors liste'],
  'Move {step} to': ['{step} verschieben nach', 'Déplacer {step} vers'],
  'Move all {n} steps of {spot} to': ['Alle {n} Schritte von {spot} verschieben nach', 'Déplacer les {n} étapes de {spot} vers'],
  'Target cue': ['Ziel-Cue', 'Cue de destination'],
  'Move': ['Verschieben', 'Déplacer'],
  'Cancel': ['Abbrechen', 'Annuler'],
  'Saved': ['Gespeichert', 'Enregistré'],
  'Moved 1 step to cue {cue}': ['1 Schritt nach Cue {cue} verschoben', '1 étape déplacée vers la cue {cue}'],
  'Moved {n} steps to cue {cue}': ['{n} Schritte nach Cue {cue} verschoben', '{n} étapes déplacées vers la cue {cue}'],
  'Copied to cue {cue}, but not removed here: {err}': ['Nach Cue {cue} kopiert, aber hier nicht entfernt: {err}', 'Copiée vers la cue {cue}, mais pas supprimée ici : {err}'],
  'Not saved: {err}': ['Nicht gespeichert: {err}', 'Non enregistré : {err}'],
  'size': ['Größe', 'taille'],
  'color': ['Farbe', 'couleur'],

  // Setup
  'Loading…': ['Lade…', 'Chargement…'],
  'Loading': ['Lade', 'Chargement'],
  'Language': ['Sprache', 'Langue'],
  'Language of this device': ['Sprache dieses Geräts', 'Langue de cet appareil'],
  'Console': ['Pult', 'Console'],
  'On Eos: Setup › System › Show Control › OSC – enable OSC TCP, format 1.1 (port 3037). The bridge only <b>asks</b> Eos questions (get / subscribe / ping); it never sends commands.': [
    'Auf Eos: Setup › System › Show Control › OSC – OSC TCP aktivieren, Format 1.1 (Port 3037). Die Bridge <b>fragt</b> Eos nur ab (get / subscribe / ping); sie sendet nie Befehle.',
    'Sur Eos : Setup › System › Show Control › OSC – activer OSC TCP, format 1.1 (port 3037). Le bridge ne fait que <b>interroger</b> Eos (get / subscribe / ping) ; il n’envoie jamais de commandes.'],
  'Eos IP address': ['Eos-IP-Adresse', 'Adresse IP d’Eos'],
  'Saved consoles': ['Gespeicherte Pulte', 'Consoles enregistrées'],
  'New console…': ['Neues Pult…', 'Nouvelle console…'],
  'Remove from list': ['Aus der Liste entfernen', 'Retirer de la liste'],
  'Console name': ['Name des Pults', 'Nom de la console'],
  'e.g. Main, Backup, Nomad': ['z. B. Haupt, Backup, Nomad', 'p. ex. Principale, Secours, Nomad'],
  'Cue list (0 = follow active list)': ['Cueliste (0 = aktiver Liste folgen)', 'Liste de cues (0 = suivre la liste active)'],
  'Bridge network': ['Netzwerk der Bridge', 'Réseau du bridge'],
  'Takes effect after the bridge restarts (unplug / replug power). Without DHCP or if DHCP fails, the static address is used.': [
    'Wirkt nach einem Neustart der Bridge (Strom aus / ein). Ohne DHCP oder wenn DHCP fehlschlägt, gilt die statische Adresse.',
    'Prend effet après le redémarrage du bridge (débrancher / rebrancher). Sans DHCP ou si DHCP échoue, l’adresse statique est utilisée.'],
  'Use DHCP': ['DHCP verwenden', 'Utiliser DHCP'],
  'Static IP': ['Statische IP', 'IP statique'],
  'Subnet mask': ['Subnetzmaske', 'Masque de sous-réseau'],
  'Gateway': ['Gateway', 'Passerelle'],
  'Levels are read passively from sACN. The address is the channel\'s intensity (universe/address, e.g. 2/1). "Fetch addresses from Eos" fills addresses from the patch.': [
    'Die Werte werden passiv aus sACN gelesen. Die Adresse ist die Intensität des Kanals (Universe/Adresse, z. B. 2/1). „Adressen von Eos holen“ übernimmt die Adressen aus dem Patch.',
    'Les niveaux sont lus passivement en sACN. L’adresse est celle de l’intensité du circuit (univers/adresse, p. ex. 2/1). « Récupérer les adresses d’Eos » les reprend du patch.'],
  'Add channels': ['Kanäle hinzufügen', 'Ajouter des circuits'],
  '1-10, 21, 50 thru 55': ['1-10, 21, 50 thru 55', '1-10, 21, 50 thru 55'],
  'Add': ['Hinzufügen', 'Ajouter'],
  'Fetch addresses from Eos': ['Adressen von Eos holen', 'Récupérer les adresses d’Eos'],
  'No channels yet.': ['Noch keine Kanäle.', 'Aucun circuit.'],
  'Channel': ['Kanal', 'Circuit'],
  'Label': ['Bezeichnung', 'Nom'],
  'Address': ['Adresse', 'Adresse'],
  '16-bit': ['16 Bit', '16 bits'],
  'Remove channel {n}': ['Kanal {n} entfernen', 'Supprimer le circuit {n}'],
  'Save settings': ['Einstellungen speichern', 'Enregistrer les réglages'],
  'Follow spots': ['Verfolger', 'Poursuites'],
  'Name': ['Name', 'Nom'],
  'Operator': ['Bediener', 'Opérateur'],
  'Color': ['Farbe', 'Couleur'],
  'Save follow spots': ['Verfolger speichern', 'Enregistrer les poursuites'],
  'Files &amp; print': ['Dateien &amp; Drucken', 'Fichiers &amp; impression'],
  'Notes are stored on the bridge\'s SD card, one file per Eos show. Save a copy before each show. On a phone or tablet, pick the USB stick in the save / open dialog (Files app).': [
    'Die Schritte liegen auf der SD-Karte der Bridge, eine Datei pro Eos-Show. Vor jeder Vorstellung eine Kopie sichern. Auf Handy oder Tablet im Speichern-/Öffnen-Dialog den USB-Stick wählen (App „Dateien“).',
    'Les étapes sont enregistrées sur la carte SD du bridge, un fichier par show Eos. Faites une copie avant chaque représentation. Sur téléphone ou tablette, choisissez la clé USB dans la fenêtre enregistrer / ouvrir (app Fichiers).'],
  'Notes': ['Schritte', 'Étapes'],
  'Every change in Edit is saved automatically. When Eos loads a show, the bridge loads that show\'s notes.': [
    'Jede Änderung in Bearbeiten wird automatisch gespeichert. Lädt Eos eine Show, lädt die Bridge die Schritte dieser Show.',
    'Chaque modification dans Éditer est enregistrée automatiquement. Quand Eos charge un show, le bridge charge les étapes de ce show.'],
  'Notes NOT saved – check the SD card in the bridge': ['Schritte NICHT gespeichert – SD-Karte in der Bridge prüfen', 'Étapes NON enregistrées – vérifiez la carte SD du bridge'],
  'SD card': ['SD-Karte', 'Carte SD'],
  'OK': ['OK', 'OK'],
  'not found': ['nicht gefunden', 'introuvable'],
  'write error': ['Schreibfehler', 'erreur d’écriture'],
  'Notes file': ['Datei der Schritte', 'Fichier des étapes'],
  'Download notes': ['Schritte herunterladen', 'Télécharger les étapes'],
  'Download CSV': ['CSV herunterladen', 'Télécharger en CSV'],
  'Load notes file…': ['Schritte-Datei laden…', 'Charger un fichier d’étapes…'],
  'Settings': ['Einstellungen', 'Réglages'],
  'Console, channels and follow spots – to set up a spare bridge from the same file.': [
    'Pult, Kanäle und Verfolger – um eine Ersatz-Bridge mit derselben Datei einzurichten.',
    'Console, circuits et poursuites – pour configurer un bridge de secours avec le même fichier.'],
  'Download settings': ['Einstellungen herunterladen', 'Télécharger les réglages'],
  'Load settings file…': ['Einstellungs-Datei laden…', 'Charger un fichier de réglages…'],
  'Print / PDF': ['Drucken / PDF', 'Imprimer / PDF'],
  'Cue sheets with the steps. Choose "Save as PDF" in the print dialog to keep a file.': [
    'Cue-Listen mit den Schritten. Im Druckdialog „Als PDF speichern“ wählen, um eine Datei zu behalten.',
    'Feuilles de cues avec les étapes. Choisissez « Enregistrer au format PDF » dans la fenêtre d’impression pour garder un fichier.'],
  'What to print': ['Was drucken', 'Quoi imprimer'],
  'Status': ['Status', 'État'],
  'Firmware': ['Firmware', 'Firmware'],
  'Uptime': ['Laufzeit', 'En marche depuis'],
  'Queries sent': ['Gesendete Abfragen', 'Requêtes envoyées'],
  'read-only': ['nur lesend', 'lecture seule'],
  'Refused': ['Abgelehnt', 'Refusées'],
  'connected': ['verbunden', 'connectée'],
  'connecting': ['verbinde', 'connexion'],
  'disconnected': ['getrennt', 'déconnectée'],
  'unconfigured': ['nicht eingerichtet', 'non configurée'],
  'Saved – restart the bridge for the network change': ['Gespeichert – Bridge für die Netzwerkänderung neu starten', 'Enregistré – redémarrez le bridge pour le changement réseau'],
  'Settings saved': ['Einstellungen gespeichert', 'Réglages enregistrés'],
  'Asked Eos for {n} channels': ['{n} Kanäle bei Eos abgefragt', '{n} circuits demandés à Eos'],
  'Follow spots saved': ['Verfolger gespeichert', 'Poursuites enregistrées'],
  'Info': ['Info', 'Infos'],
  'Built by CB-Lux and Claude.': ['Entwickelt von CB-Lux und Claude.', 'Développé par CB-Lux et Claude.'],
  'Read-only towards Eos: the bridge only asks questions, it never sends commands.': [
    'Nur lesend gegenüber Eos: Die Bridge stellt nur Abfragen und sendet nie Befehle.',
    'Lecture seule vis-à-vis d’Eos : le bridge ne fait que des requêtes, il n’envoie jamais de commandes.'],
  'Source code on GitHub': ['Quellcode auf GitHub', 'Code source sur GitHub'],
  'With GO': ['Mit GO', 'Avec le GO'],
  'in cue': ['im Cue', 'dans la cue'],
  'GO / in cue': ['GO / im Cue', 'GO / dans la cue'],
  'Details to print': ['Zu druckende Details', 'Détails à imprimer'],
  'Contact: {email}': ['Kontakt: {email}', 'Contact : {email}'],

  // Files dialogs
  '{file} is not an Eos Follow settings file': ['{file} ist keine Eos-Follow-Einstellungsdatei', '{file} n’est pas un fichier de réglages Eos Follow'],
  '{file} is not an Eos Follow notes file': ['{file} ist keine Eos-Follow-Schritte-Datei', '{file} n’est pas un fichier d’étapes Eos Follow'],
  'Load settings': ['Einstellungen laden', 'Charger les réglages'],
  'Eos IP': ['Eos-IP', 'IP d’Eos'],
  'Cue list': ['Cueliste', 'Liste de cues'],
  'follow active list': ['aktiver Liste folgen', 'suivre la liste active'],
  'This replaces the console, channel and follow-spot settings of this bridge. Notes are not changed.': [
    'Ersetzt die Pult-, Kanal- und Verfolger-Einstellungen dieser Bridge. Die Schritte bleiben unverändert.',
    'Remplace les réglages console, circuits et poursuites de ce bridge. Les étapes ne changent pas.'],
  'Also apply the network settings ({net})': ['Auch die Netzwerk-Einstellungen übernehmen ({net})', 'Appliquer aussi les réglages réseau ({net})'],
  'static': ['statisch', 'statique'],
  'Settings loaded': ['Einstellungen geladen', 'Réglages chargés'],
  'Settings loaded – restart the bridge for the network change': ['Einstellungen geladen – Bridge für die Netzwerkänderung neu starten', 'Réglages chargés – redémarrez le bridge pour le changement réseau'],
  '1 step': ['1 Schritt', '1 étape'],
  '{n} steps': ['{n} Schritte', '{n} étapes'],
  'Load notes': ['Schritte laden', 'Charger les étapes'],
  '{cues} cues, {steps} steps. {inList} of these cues are in the current cue list.': [
    '{cues} Cues, {steps} Schritte. {inList} dieser Cues sind in der aktuellen Cueliste.',
    '{cues} cues, {steps} étapes. {inList} de ces cues sont dans la liste de cues actuelle.'],
  'Merge – take only the spots ticked below, keep the others': ['Zusammenführen – nur die unten angehakten Verfolger übernehmen, die anderen behalten', 'Fusionner – reprendre seulement les poursuites cochées, garder les autres'],
  'Replace all notes of the current show (and the spot names)': ['Alle Schritte der aktuellen Show ersetzen (und die Verfolger-Namen)', 'Remplacer toutes les étapes du show actuel (et les noms des poursuites)'],
  'Merge: each ticked spot is replaced by its steps from the file. Cues are matched by Eos UID, then by cue number.': [
    'Zusammenführen: Jeder angehakte Verfolger erhält seine Schritte aus der Datei. Cues werden über die Eos-UID, dann über die Cue-Nummer zugeordnet.',
    'Fusionner : chaque poursuite cochée reçoit ses étapes du fichier. Les cues sont associées par UID Eos, puis par numéro.'],
  'All notes replaced': ['Alle Schritte ersetzt', 'Toutes les étapes remplacées'],
  'Tick at least one spot': ['Mindestens einen Verfolger anhaken', 'Cochez au moins une poursuite'],
  'Merged {spots}': ['Zusammengeführt: {spots}', 'Fusionné : {spots}'],

  // Print
  'All spots on one sheet': ['Alle Verfolger auf einem Blatt', 'Toutes les poursuites sur une feuille'],
  'Every spot – one page each': ['Jeder Verfolger – je eine Seite', 'Chaque poursuite – une page chacune'],
  'printed': ['gedruckt', 'imprimé le'],
  'not in cue list': ['nicht in der Cueliste', 'hors liste de cues'],
  'Steps': ['Schritte', 'Étapes'],
  'Spot': ['Verfolger', 'Poursuite'],
  'No steps for this spot.': ['Keine Schritte für diesen Verfolger.', 'Aucune étape pour cette poursuite.'],
  'No steps yet.': ['Noch keine Schritte.', 'Pas encore d’étapes.'],
  'Follow spots – all cues': ['Verfolger – alle Cues', 'Poursuites – toutes les cues'],

  // Users
  'Not allowed for {user}': ['Nicht erlaubt für {user}', 'Non autorisé pour {user}'],
  'Admin': ['Admin', 'Admin'],
  'Guest': ['Gast', 'Invité'],
  'Log in': ['Anmelden', 'Se connecter'],
  'Who are you?': ['Wer bist du?', 'Qui êtes-vous ?'],
  'Logged in as {user}.': ['Angemeldet als {user}.', 'Connecté en tant que {user}.'],
  'Logged in as {user}': ['Angemeldet als {user}', 'Connecté en tant que {user}'],
  'Logged out': ['Abgemeldet', 'Déconnecté'],
  'Light manager': ['Lichtverantwortliche/r', 'Régisseur lumière'],
  'No users yet. The admin adds them in Setup › Users.': ['Noch keine Benutzer. Der Admin legt sie unter Setup › Benutzer an.', 'Pas encore d’utilisateurs. L’admin les ajoute dans Réglages › Utilisateurs.'],
  'User name': ['Benutzername', 'Nom d’utilisateur'],
  'Password': ['Passwort', 'Mot de passe'],
  'Log out': ['Abmelden', 'Se déconnecter'],
  'Log in as admin': ['Als Admin anmelden', 'Connexion admin'],
  'Read only – only {user} or a light manager can change {spot}.': ['Nur lesen – nur {user} oder Lichtverantwortliche können {spot} ändern.', 'Lecture seule – seul(e) {user} ou un régisseur lumière peut modifier {spot}.'],
  'LM': ['LV', 'RL'],
  'Role': ['Rolle', 'Rôle'],
  'Move up': ['Nach oben', 'Monter'],
  'Move down': ['Nach unten', 'Descendre'],
  'You can watch Show and Follow. Log in (top right) to edit.': ['Du kannst Show und Verfolger ansehen. Zum Bearbeiten oben rechts anmelden.', 'Vous pouvez suivre Show et Poursuite. Connectez-vous (en haut à droite) pour modifier.'],
  'Users': ['Benutzer', 'Utilisateurs'],
  'Each follow-spot user gets one spot (in this order) and can only change that spot. Light managers can change all spots. Without users, all 10 spots are shown.': [
    'Jeder Verfolger-Benutzer bekommt einen Verfolger (in dieser Reihenfolge) und kann nur diesen ändern. Lichtverantwortliche können alle ändern. Ohne Benutzer werden alle 10 Verfolger gezeigt.',
    'Chaque utilisateur de poursuite reçoit une poursuite (dans cet ordre) et ne peut modifier que celle-ci. Les régisseurs lumière peuvent tout modifier. Sans utilisateurs, les 10 poursuites sont affichées.'],
  'No users yet.': ['Noch keine Benutzer.', 'Pas encore d’utilisateurs.'],
  'Follow-spot user': ['Verfolger-Benutzer', 'Utilisateur poursuite'],
  'Save users': ['Benutzer speichern', 'Enregistrer les utilisateurs'],
  'Users saved': ['Benutzer gespeichert', 'Utilisateurs enregistrés'],
  'Admin account': ['Admin-Konto', 'Compte admin'],
  'The admin password is still the default (admin / password). Please change it.': ['Das Admin-Passwort ist noch das Standardpasswort (admin / password). Bitte ändern.', 'Le mot de passe admin est encore celui par défaut (admin / password). Veuillez le changer.'],
  'New password': ['Neues Passwort', 'Nouveau mot de passe'],
  'Repeat new password': ['Neues Passwort wiederholen', 'Répéter le nouveau mot de passe'],
  'Forgotten? Connect the bridge by USB and type RESET ADMIN in the serial monitor: back to admin / password.': ['Vergessen? Bridge per USB verbinden und im seriellen Monitor RESET ADMIN eingeben: zurück zu admin / password.', 'Oublié ? Branchez le bridge en USB et tapez RESET ADMIN dans le moniteur série : retour à admin / password.'],
  'Save admin account': ['Admin-Konto speichern', 'Enregistrer le compte admin'],
  'Admin account saved': ['Admin-Konto gespeichert', 'Compte admin enregistré'],
  'The two passwords are not the same': ['Die beiden Passwörter sind nicht gleich', 'Les deux mots de passe sont différents'],
  'At most 10 follow-spot users': ['Höchstens 10 Verfolger-Benutzer', '10 utilisateurs de poursuite au maximum'],
  'At most 4 light managers': ['Höchstens 4 Lichtverantwortliche', '4 régisseurs lumière au maximum'],

  // Firmware update
  'Firmware update': ['Firmware-Update', 'Mise à jour du firmware'],
  'Installed: {v}': ['Installiert: {v}', 'Installé : {v}'],
  'Download the latest version (eos-follow-teensy41.hex)': ['Neueste Version herunterladen (eos-follow-teensy41.hex)', 'Télécharger la dernière version (eos-follow-teensy41.hex)'],
  'Pick the .hex file and press Update. Notes, settings and users stay. The bridge restarts by itself (about 30 s).': [
    'Die .hex-Datei wählen und Update drücken. Schritte, Einstellungen und Benutzer bleiben. Die Bridge startet von selbst neu (ca. 30 s).',
    'Choisissez le fichier .hex et appuyez sur Mettre à jour. Étapes, réglages et utilisateurs sont conservés. Le bridge redémarre tout seul (env. 30 s).'],
  'Choose .hex file…': ['.hex-Datei wählen…', 'Choisir le fichier .hex…'],
  'Update': ['Update', 'Mettre à jour'],
  'Also possible without a browser: copy the file to the SD card as eos-follow.hex and restart the bridge.': [
    'Geht auch ohne Browser: die Datei als eos-follow.hex auf die SD-Karte kopieren und die Bridge neu starten.',
    'Possible aussi sans navigateur : copiez le fichier sur la carte SD sous le nom eos-follow.hex et redémarrez le bridge.'],
  'This bridge runs on a PC: replace the program file to update it.': ['Diese Bridge läuft auf einem PC: zum Aktualisieren die Programmdatei ersetzen.', 'Ce bridge tourne sur un PC : remplacez le fichier du programme pour le mettre à jour.'],
  '{file} is not a complete .hex firmware file.': ['{file} ist keine vollständige .hex-Firmwaredatei.', '{file} n’est pas un fichier firmware .hex complet.'],
  'Update firmware': ['Firmware aktualisieren', 'Mettre à jour le firmware'],
  'The bridge installs the new firmware and restarts. Follow screens stop for about 30 s.': ['Die Bridge installiert die neue Firmware und startet neu. Die Verfolger-Bildschirme stehen ca. 30 s still.', 'Le bridge installe le nouveau firmware et redémarre. Les écrans de poursuite s’arrêtent env. 30 s.'],
  'Do not unplug the bridge until it is back.': ['Die Bridge nicht ausstecken, bis sie wieder da ist.', 'Ne débranchez pas le bridge avant son retour.'],
  'Preparing…': ['Vorbereiten…', 'Préparation…'],
  'Sending {n} %': ['Senden {n} %', 'Envoi {n} %'],
  'Checking…': ['Prüfen…', 'Vérification…'],
  'Update refused: {err}. The old firmware keeps running.': ['Update abgelehnt: {err}. Die alte Firmware läuft weiter.', 'Mise à jour refusée : {err}. L’ancien firmware continue de fonctionner.'],
  'Installing – do not unplug. The bridge restarts…': ['Installieren – nicht ausstecken. Die Bridge startet neu…', 'Installation – ne pas débrancher. Le bridge redémarre…'],
  'Updated: {from} → {to}. Reloading…': ['Aktualisiert: {from} → {to}. Seite wird neu geladen…', 'Mis à jour : {from} → {to}. Rechargement…'],
  'The bridge has not come back. Check its power, or flash it by USB (Teensy Loader).': ['Die Bridge ist nicht zurück. Strom prüfen oder per USB flashen (Teensy Loader).', 'Le bridge n’est pas revenu. Vérifiez l’alimentation ou flashez-le en USB (Teensy Loader).'],
};

function loadLang() {
  let saved = null;
  try { saved = JSON.parse(localStorage.getItem('eosfollow.lang')); } catch { /* private mode */ }
  if (LANGS.some(([v]) => v === saved)) return saved;
  const nav = String(navigator.language || 'en').slice(0, 2).toLowerCase();
  return LANGS.some(([v]) => v === nav) ? nav : 'en';
}
let LANG = loadLang();

function saveLang(lang) {
  LANG = LANGS.some(([v]) => v === lang) ? lang : 'en';
  try { localStorage.setItem('eosfollow.lang', JSON.stringify(LANG)); } catch { /* private mode */ }
}

function t(key, vars) {
  const i = LANG === 'de' ? 0 : LANG === 'fr' ? 1 : -1;
  let s = (i >= 0 && TR[key] && TR[key][i]) || key;
  if (vars) s = s.replace(/\{(\w+)\}/g, (m, k) => (k in vars ? String(vars[k]) : m));
  return s;
}

// Static text in index.html: data-i18n holds the English text, data-i18n-aria the English aria-label.
function applyStaticI18n() {
  document.documentElement.lang = LANG;
  document.querySelectorAll('[data-i18n]').forEach((el) => { el.textContent = t(el.dataset.i18n); });
  document.querySelectorAll('[data-i18n-aria]').forEach((el) => { el.setAttribute('aria-label', t(el.dataset.i18nAria)); });
}
