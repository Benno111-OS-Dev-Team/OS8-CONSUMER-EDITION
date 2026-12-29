# Instalar OS 8

> [English](../../INSTALL.md) | [中文](../zh-CN/INSTALL.md) | [Français](../fr-FR/INSTALL.md) | **Español** | [日本語](../ja-JP/INSTALL.md) | [العربية](../ar-MA/INSTALL.md) | [Українська](../uk-UA/INSTALL.md)

## Compilar las imágenes

Prepara el entorno de compilación y configura una compilación como se describe en [Compilar OS 8 por tu cuenta](README.md#compilar-libernt-por-tu-cuenta). Después compila la imagen que necesites desde la carpeta de salida, por ejemplo `output-Clang-amd64-debug`:

| Comando | Crea | Sirve para |
|---|---|---|
| `ninja liberntiso` | `OS8.iso` | Ejecutar OS 8 desde una imagen de CD, o iniciar desde ella la instalación de OS 8 e instalar OS 8 en un disco. |
| `ninja liberntimg` | `OS8.img` | Arrancar un disco con OS 8 ya instalado. Arranca con UEFI o BIOS. |
| `ninja liberntvhd` | `OS8.vhd`, `OS8.vhdx` | Usar el mismo disco preinstalado en máquinas virtuales: el VHD en VirtualBox y en Hyper-V de generación 1, el VHDX en Hyper-V de generación 2, que no acepta discos VHD. |

Cada destino compila primero todo lo que necesita, y los archivos se escriben en la carpeta de salida.

## Instalar desde el CD de instalación

Arranca `OS8.iso` en una máquina virtual o en un PC y sigue las instrucciones de la instalación de OS 8. La instalación muestra las unidades igual que el instalador de Windows, y puede crear, eliminar, formatear, reducir y ampliar particiones. Instala OS 8 en NTFS y crea la partición del sistema EFI que necesita.

## Usar el disco preinstalado

`OS8.img` no necesita instalación. Inícialo en una máquina virtual como QEMU, o escríbelo en una unidad USB o una tarjeta SD y arranca el equipo desde ella. Usa `OS8.vhd` en las máquinas virtuales que aceptan discos VHD, y `OS8.vhdx` en las máquinas virtuales Hyper-V de generación 2, con el arranque seguro desactivado.

El disco preinstalado también incluye la instalación de OS 8. Ejecuta `C:\<arquitectura>\libernt.exe`, por ejemplo `C:\arm64\libernt.exe`, para instalar OS 8 en otro disco desde el sistema en ejecución.

## Ayuda
