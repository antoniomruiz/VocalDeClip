# Vocal DeClip 0.1.0 — Apple Silicon / Logic Pro

**Estado: prototipo de código fuente con compilación en la nube preparada. Este
archivo NO contiene un instalador compilado.** Las pruebas del motor C++ se
ejecutaron en Linux, no en Logic Pro. El servidor necesita ejecutar la
compilación y pasar la validación AU de Apple antes de publicar el instalador.

## Cómo obtener el .pkg sin instalar Xcode

1. Descomprime este ZIP. Entra en la carpeta VocalDeClip.
2. En https://github.com/new, crea un repositorio de tu propiedad, preferiblemente
   privado, con nombre VocalDeClip. Se necesita una cuenta de GitHub. Inicializa
   con un README si quieres usar el botón de subir archivos; asegúrate de que la
   rama predeterminada se llame main.
3. En tu repositorio, elige Add file > Upload files. Desde Finder, pulsa
   Cmd + Mayús + punto para mostrar carpetas ocultas y sube **el contenido**
   de VocalDeClip (no la carpeta contenedora): CMakeLists.txt, src, tests,
   .github, .gitignore, LEEME.md, LICENCIA.md y RESULTADOS.txt. Conserva las rutas.
   Pulsa Commit changes. Si la web no permite subir .github, crea un archivo
   en Add file > Create new file con nombre .github/workflows/build.yml y pega
   el contenido del archivo BUILD_WORKFLOW.txt que se adjunta en este ZIP.
   Ese archivo es una copia visible del workflow y puedes omitir subirlo.
4. Abre Actions > Generar instalador ARM64. Si no empezó al subir los archivos,
   selecciona Run workflow > main. Confirma los permisos de Actions si se pide.
   Se utilizará un servidor macOS ARM64. Comprueba los minutos/cuota del plan
   de GitHub antes: los repositorios privados pueden estar sujetos a cuotas/cargos.
5. Cuando aparezca la marca verde del trabajo, entra en la ejecución y baja a
   Artifacts. Descarga VocalDeClip-installer-arm64 y descomprime el ZIP.
   Dentro estarán VocalDeClip.pkg y su SHA256.txt.
6. Si la compilación o auval falla, **no se genera el instalador**. Guarda el
   registro de error y compártelo para corregirlo; no intentes instalar archivos
   incompletos.

Documentación: https://docs.github.com/es/actions/how-tos/manage-workflow-runs/download-workflow-artifacts

## Instalación y uso (cuando el paquete exista)

- Cierra Logic Pro. Ejecuta VocalDeClip.pkg desde el archivo generado por tu
  propio repositorio. El paquete instala un Audio Unit en
  /Library/Audio/Plug-Ins/Components/Vocal DeClip.component, sin descargas
  adicionales ni scripts de instalación.
- Importante: se crea una firma ad hoc para la unidad en la máquina de
  compilación, pero el instalador **no está firmado con Developer ID ni
  notarizado**. macOS puede bloquear la instalación o carga. No desactives
  Gatekeeper ni otras protecciones. Para distribución sin avisos se requiere
  firma y notarización válidas de Apple.
- Abre Logic Pro. Busca Audio FX > Audio Units > Vocal Tools > Vocal DeClip;
  según la versión de Logic puede variar la presentación. Si no aparece,
  revisa el gestor de plugins de Logic y si pasó la validación. Prueba en una
  copia del proyecto antes de utilizarlo en una sesión importante.
- Ponlo antes de EQ, Silk Vocal, compresor y reverb. Empieza con Auto detect
  activado, Recovery al 100%, High quality activado y Output a -6 dB.
- Compara con Compare original al mismo nivel. Si quieres escuchar solo lo
  reconstruido, usa Delta y desactiva Compare.
- Si Auto no localiza los picos, desactívalo y ajusta Threshold al nivel
  mínimo de las mesetas. El detector no procesa todos los sonidos que superan
  el umbral: requiere que haya una meseta compatible con clipping.
- Vigila el medidor de salida. Bájalo más si aparece rojo: no hay limitador
  automático para no alterar la dinámica de los coros.
- Para eliminar esta versión, cierra Logic y elimina únicamente su archivo
  .component de la carpeta de instalación (puede pedir autorización).

## Funcionalidad

- Audio Unit v2, efecto mono/estéreo, ARM64, mínimo macOS 13; dirigido a macOS 15.
- Identificación de mesetas repetidas compatibles con clipping digital.
- Interpolación cúbica de Hermite, restringida a la polaridad del pico.
- Predicción autorregresiva bidireccional opcional con comprobación de
  consistencia y fallback a interpolación.
- Procesamiento en ventanas con 16 ms aproximadamente de latencia declarada
  al host, conservación del estado entre bloques, sin asignaciones de memoria
  en el bucle de audio después de prepareToPlay.
- Ajustes recuperables en el proyecto; controles automatizables, medidores de
  entrada y salida e indicador de detección. La interfaz incluye medidores,
  no un historial gráfico de formas de onda.
- Este algoritmo es independiente, no utiliza código de iZotope.

**Limitaciones:** detecta sobre todo clipping digital de techo plano, incluso
si después se atenuó la grabación. No está diseñado para distorsión armónica
analógica suave, micrófonos rotos, artefactos de codificación ni pasajes de
saturación continua sin flancos limpios. No recupera necesariamente el audio
original. El modo de calidad alta puede tener un mayor coste de CPU; no se ha
medido en Logic. La exactitud depende de la señal y del grado de clipping.
Las pruebas son sintéticas, no una comparación con RX ni con coros reales.

## Dependencias
JUCE 8 (versión fijada en CMakeLists.txt), C++17 y CMake. El servidor descarga
JUCE y utiliza sus herramientas Mac ya instaladas. No se instala Xcode en el
equipo del usuario. Consulte LICENCIA.md antes de redistribuir un binario.
