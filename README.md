<h1 align="center">Teslagrad</h1>
<p align="center"><strong>Port de Dani · R36S y R36S Max</strong><br>Android 2.2 ARM64 · Unity · ≈ 45,5 FPS estimados</p>
<p align="center"><img src="portada.webp" width="540" alt="Teslagrad"></p>
<p align="center">
<a href="https://github.com/Riosporteador124/teslagrad-r36s/releases/download/teslagrad-2026-12-28/teslagrad.zip"><img src="https://img.shields.io/badge/Descargar_port-ZIP-c81f35?style=for-the-badge" alt="Descargar port ZIP"></a>
<a href="https://riosporteador124.github.io/ports-by-dani/#ports"><img src="https://img.shields.io/badge/Ports_by_Dani-Cat%C3%A1logo-24292f?style=for-the-badge" alt="Ports by Dani · Catálogo"></a>
</p>
<p align="center"><a href="#instalación">Instalación</a> · <a href="#controles">Controles</a> · <a href="#rendimiento">Rendimiento</a> · <a href="#ayuda">Ayuda</a> · <a href="https://github.com/Riosporteador124/teslagrad-r36s/releases/tag/teslagrad-2026-12-28">Ver release</a></p>

Explora la Torre Tesla y combina cargas magnéticas para mover plataformas, esquivar obstáculos y resolver puzles. El port adapta el juego a los mandos físicos y a la pantalla de tu portátil Linux.

## Qué necesitas

Usa tu propia copia de **Teslagrad para Android 2.2 ARM64**, paquete `com.Rain.Teslagrad`. La versión de PC y otras revisiones de Android son incompatibles. El ZIP del port no contiene el juego.

| Formato | Archivos que debes copiar a `teslagrad/gamedata/` |
|---|---|
| APK + OBB | APK de la versión 2.2 y su archivo `main.96.com.Rain.Teslagrad.obb` |
| XAPK | Un XAPK completo de la misma revisión que incluya ambos archivos |

## Instalación

> [!IMPORTANT]
> Guarda una copia de tus originales fuera de la tarjeta. Tras comprobar la instalación, el preparador elimina de `gamedata/` las entradas utilizadas para liberar espacio.

1. Descarga [teslagrad.zip](https://github.com/Riosporteador124/teslagrad-r36s/releases/download/teslagrad-2026-12-28/teslagrad.zip) y extrae el contenido completo. Coloca `Teslagrad.sh` y la carpeta `teslagrad/` directamente en `ports/` de la microSD.
2. Copia los archivos de **una** de las opciones de la tabla en `ports/teslagrad/gamedata/`.
3. Abre **Teslagrad** desde Ports. El primer inicio verifica la edición y prepara los recursos. Espera a que termine la barra de progreso.
4. Para interrumpir la preparación, pulsa **Select + Start**. Conserva los archivos y vuelve a abrir el port para aprovechar el trabajo completado.

**Preparación alternativa en Windows x64.** Extrae el ZIP en el PC y abre `teslagrad/Verificar adaptador.cmd`. Añade los datos a `gamedata/` y ejecuta `teslagrad/PREPARAR DATOS.cmd`. Al terminar, copia el lanzador y toda la carpeta a `ports/`.

## Controles

| Botón | Acción |
|---|---|
| L1 | Aplicar carga negativa |
| R1 | Aplicar carga positiva |
| Select | Abrir el mapa |
| Start | Abrir el menú de pausa y guardado |
| R3 · pulsar el stick derecho | Mostrar u ocultar el contador de FPS |
| Select + Start | Salir de la partida o cancelar la preparación |

Las cargas requieren el equipo correspondiente. Guarda antes de salir. Para respaldar tu progreso, cierra el juego y copia las carpetas `home/`, `userdata/` y `saves/` que estén presentes dentro del port. Las copias de seguridad son manuales.

## Rendimiento

El promedio estimado es de **45,5 FPS** en R36S Max con dArkOS4Clone. El límite configurado es de 60 FPS. La carga gráfica puede afectar a la fluidez. El contador empieza oculto en cada sesión.

| Consola | Resolución interna al 75 % | Salida a pantalla completa |
|---|---|---|
| R36S | 480 × 360 | 640 × 480 |
| R36S Max | 540 × 540 | 720 × 720 |

El [perfil gráfico](teslagrad/game-env.sh) usa `TESLAGRAD_RENDER_PCT=75`. El valor `100` permite renderizar a resolución nativa y aumenta el trabajo de la GPU.

**Sistemas del catálogo** · dArkOSClone, ArkOSClone, dArkOS RE, dArkOS EN y DavOS. Las mediciones corresponden a la R36S Max. La R36S estándar y los demás firmwares requieren comprobación física.

## Ayuda

- **No aparece en Ports.** Comprueba que el lanzador esté en `ports/Teslagrad.sh` y que la carpeta del port esté a su lado.
- **El preparador rechaza los datos.** Revisa la arquitectura ARM64, el identificador y la revisión del OBB. Si usas XAPK, comprueba que contenga los datos adicionales.
- **El juego vuelve al menú.** Conserva `teslagrad/log.txt` y los registros de `teslagrad/reports/` si existen. [Abre una incidencia](https://github.com/Riosporteador124/teslagrad-r36s/issues) con el modelo, firmware y método de instalación. Evita adjuntar archivos comerciales.

<details>
<summary>Verificar la descarga y los originales con SHA-256</summary>

En PowerShell, abre la carpeta de descarga y ejecuta `Get-FileHash -Algorithm SHA256 -LiteralPath ".\teslagrad.zip"`. Compara el resultado con [SHA256SUMS.txt](SHA256SUMS.txt).

| Archivo de tu copia | SHA-256 esperado |
|---|---|
| APK | `f88d329190429657ea986637e9fe4005ccf414dd46301133863d3431112ec0c9` |
| OBB | `53fa0cfe7b704c8b8563b5e649bfc0e1c7a29f613001cb983a60dc5e6ad0e201` |

</details>

## Código y licencias

Port por **Dani** · [Lanzador](Teslagrad.sh) · [Preparador](teslagrad/preparar.py) · [Mandos](teslagrad/source/comfort_controls.h) · [Contador de FPS](teslagrad/source/fps_overlay.c)

El cargador y la integración de NextOS se distribuyen bajo [GPL versión 3](teslagrad/licenses/NextOS-LICENSE). Consulta los [créditos de NextOS](teslagrad/licenses/NextOS-NOTICE.md) y los [avisos del paquete](teslagrad/licenses/ADAPTER-NOTICE.txt). Los componentes de Python conservan sus licencias en el ZIP. El juego y su portada pertenecen a sus respectivos titulares.

Para instalar, utiliza el ZIP de la release, que incluye las bibliotecas y herramientas necesarias.
