#!/bin/bash
# Tests des transferts et du client, sans le vrai serveur ni l'interface.
#   make test       exécution normale
#   make valgrind   la même chose sous valgrind (fuites et erreurs mémoire)

cd "$(dirname "$0")/.." || exit 1
bin=$PWD/bin
work=$(mktemp -d)
failures=0

valgrind=""
if [ "$1" = valgrind ]; then
    valgrind="valgrind -q --leak-check=full --error-exitcode=99"
fi

# check <nom du test> <commande...> : le test réussit si la commande réussit
check() {
    name=$1
    shift
    if "$@" > /dev/null 2>&1; then
        echo "  OK     $name"
    else
        echo "  ECHEC  $name"
        failures=$((failures + 1))
    fi
}

# client <code de retour attendu> <options...>
client() {
    wanted=$1
    shift
    $valgrind "$bin/ftp_client" -P "$port" "$@" > "$work/out" 2>&1 < /dev/null
    code=$?
    if [ $code -ne "$wanted" ]; then
        echo "  ECHEC  code $code au lieu de $wanted : ftp_client $*"
        cat "$work/out"
        failures=$((failures + 1))
    fi
}

mkdir "$work/unit" "$work/srv" "$work/dl" "$work/tout"
$valgrind "$bin/test_transfer" "$work/unit" || failures=$((failures + 1))

# Dossier de test : espaces, fichier vide, dossier vide, profondeur, lien.
src="$work/mon projet"
mkdir -p "$src/a/b/c" "$src/dossier vide"
touch "$src/vide"
echo bonjour > "$src/ fichier 12 r"
head -c 3000000 /dev/urandom > "$src/a/b/c/gros.bin"
seq 200000 > "$src/a/texte.txt"
cp -r "$src" "$work/attendu"
ln -s /etc/passwd "$src/lien"

# Le faux serveur choisit un port libre et l'affiche.
"$bin/fake_server" "$work/srv" lp25 > "$work/port" 2> "$work/log" &
server_pid=$!
trap 'kill $server_pid; rm -rf "$work"' EXIT
while kill -0 $server_pid && [ ! -s "$work/port" ]; do
    sleep 0.1
done
port=$(cat "$work/port")

echo "Envoi"
client 0 -p lp25 -u -f "$src"
check "dossier brut identique" diff -r "$work/attendu" "$work/srv/mon projet"
check "mode brut annoncé" grep -q "PUT r mon projet/a/texte.txt" "$work/log"
check "lien ignoré signalé" grep -q "1 élément(s) ignoré(s)" "$work/out"
rm -r "$work/srv/mon projet"
client 0 -p lp25 -z "$src/"
check "dossier compressé identique" diff -r "$work/attendu" "$work/srv/mon projet"
check "mode compressé annoncé" grep -q "PUT z mon projet/a/texte.txt" "$work/log"
client 0 -p lp25 -u -f "$src"
check "second envoi par-dessus le premier" diff -r "$work/attendu" "$work/srv/mon projet"
cd "$src/a" || exit 1
client 0 -p lp25 -u -f .
check "le dossier . est envoyé sous son vrai nom" diff -r "$src/a" "$work/srv/a"
ln -s "$src/a" "$work/raccourci"
client 0 -p lp25 -u "$work/raccourci"
check "lien choisi par l'utilisateur suivi" diff -r "$src/a" "$work/srv/raccourci"

echo "Téléchargement"
client 0 -p lp25 -d -f "$work/dl" "mon projet/" a/texte.txt
check "dossier identique" diff -r "$work/attendu" "$work/dl/mon projet"
check "fichier identique" cmp "$src/a/texte.txt" "$work/dl/texte.txt"
client 0 -p lp25 -d -f "$work/tout" /
check "racine complète identique" diff -r "$work/srv" "$work/tout"

echo "Suppression"
client 0 -p lp25 -r -f "mon projet/a" "mon projet/vide"
check "dossier supprimé" test ! -e "$work/srv/mon projet/a"
check "fichier supprimé" test ! -e "$work/srv/mon projet/vide"
check "le reste est intact" test -e "$work/srv/mon projet/ fichier 12 r"

echo "Erreurs"
client 1 -p mauvais -r -f a
check "mauvais mot de passe" grep -q "Wrong password" "$work/out"
check "rien n'est supprimé sans mot de passe" test -e "$work/srv/a"
client 1 -p lp25 -d -f "$work/dl" absent a/texte.txt
check "élément absent" grep -q "absent : No such file" "$work/out"
client 1 -p lp25 -u "$work/inexistant" "$src/vide"
check "l'élément suivant est quand même envoyé" test -f "$work/srv/vide"
client 1 -p lp25 -u -f /dev/null
check "élément spécial" grep -q "ni un fichier ni un dossier" "$work/out"
client 1 -p lp25 -r -f ""
check "chemin vide" grep -q "absent ou vide" "$work/out"
client 1 -p lp25 -x
check "option inconnue" grep -q "Usage" "$work/out"
client 1 -p lp25 -u -d a
check "deux actions" grep -q "Une seule action" "$work/out"
client 1 -p lp25 -u
check "aucun élément" grep -q "Aucun élément" "$work/out"
client 1 -p lp25 -i -u a
check "-i avec une action" grep -q "incompatible" "$work/out"
client 1 -P 99999 -u a
check "port invalide" grep -q "Port invalide" "$work/out"
client 1 -P 1 -p lp25 -u -f "$src"
check "serveur injoignable" grep -q "connexion impossible" "$work/out"
client 0 --help
check "aide" grep -q "Usage" "$work/out"

echo "Ctrl+C"
# truncate crée un très gros fichier qui ne prend pas de place sur le disque.
truncate -s 8G "$work/enorme"
for mode in -u -z; do
    $valgrind "$bin/ftp_client" -P "$port" -p lp25 $mode -f "$work/enorme" > "$work/out" 2>&1 &
    client_pid=$!
    # Attendre que le transfert ait commencé.
    while kill -0 $client_pid 2> /dev/null && [ ! -s "$work/srv/enorme.part" ]; do
        sleep 0.1
    done
    kill -INT $client_pid
    wait $client_pid
    check "envoi arrêté ($mode)" test $? -eq 1
    check "arrêt signalé ($mode)" grep -q "interrompu" "$work/out"
    # Si le serveur répond à un autre client, il a fini de nettoyer.
    client 0 -p lp25 -u -f "$src/vide"
    check "pas de fichier partiel ($mode)" test ! -e "$work/srv/enorme.part"
done

echo
if [ $failures -gt 0 ]; then
    echo "$failures échec(s)."
    exit 1
fi
echo "Tous les tests sont passés."
