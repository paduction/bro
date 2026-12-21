# Patches Chromium

Chaque fichier `.patch` correspond à un commit sur la branche `bro` de `chromium/src`. `scripts/patch.sh` les applique dans l'ordre des noms de fichiers.

Ne pas éditer ces fichiers à la main :

1. Modifier Chromium dans `chromium/src` (branche `bro`).
2. Committer (un commit = un patch, message clair).
3. Lancer `scripts/export-patches.sh`.

Règle d'or : garder les patchs **petits**. Le vrai code vit dans `app/` (`//bro`). Les patchs ne font que l'accrocher à Chromium. Plus ils sont petits, plus la montée de version toutes les 4 semaines est rapide.
