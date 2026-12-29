# Installer OS 8

> [English](../../INSTALL.md) | [中文](../zh-CN/INSTALL.md) | **Français** | [Español](../es-ES/INSTALL.md) | [日本語](../ja-JP/INSTALL.md) | [العربية](../ar-MA/INSTALL.md) | [Українська](../uk-UA/INSTALL.md)

## Compiler les images

Préparez l'environnement de compilation et configurez une compilation comme décrit dans [Compiler OS 8 vous-même](README.md#compiler-libernt-vous-même). Compilez ensuite l'image dont vous avez besoin depuis le dossier de sortie, par exemple `output-Clang-amd64-debug` :

| Commande | Crée | Pour |
|---|---|---|
| `ninja liberntiso` | `OS8.iso` | Lancer OS 8 depuis une image de CD, ou y démarrer l'installation de OS 8 et installer OS 8 sur un disque. |
| `ninja liberntimg` | `OS8.img` | Démarrer un disque où OS 8 est déjà installé. Il démarre en UEFI ou en BIOS. |
| `ninja liberntvhd` | `OS8.vhd`, `OS8.vhdx` | Utiliser le même disque préinstallé dans des machines virtuelles : le VHD dans VirtualBox et Hyper-V génération 1, le VHDX dans Hyper-V génération 2, qui n'accepte pas les disques VHD. |

Chaque cible compile d'abord tout ce dont elle a besoin, et les fichiers sont écrits dans le dossier de sortie.

## Installer depuis le CD d'installation

Démarrez `OS8.iso` dans une machine virtuelle ou sur un PC, et suivez les instructions de l'installation de OS 8. L'installation affiche les disques comme le programme d'installation de Windows, et peut créer, supprimer, formater, réduire et étendre des partitions. Elle installe OS 8 sur NTFS et crée la partition système EFI dont il a besoin.

## Utiliser le disque préinstallé

`OS8.img` ne nécessite aucune installation. Lancez-le dans une machine virtuelle comme QEMU, ou écrivez-le sur une clé USB ou une carte SD et démarrez la machine dessus. Utilisez `OS8.vhd` pour les machines virtuelles qui acceptent les disques VHD, et `OS8.vhdx` pour les machines virtuelles Hyper-V génération 2, avec le démarrage sécurisé désactivé.

Le disque préinstallé contient aussi l'installation de OS 8. Lancez `C:\<architecture>\libernt.exe`, par exemple `C:\arm64\libernt.exe`, pour installer OS 8 sur un autre disque depuis le système en cours d'exécution.

## Aide
