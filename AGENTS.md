# Prioridad del proyecto: desempeño y estabilidad

Directriz expresa del usuario, actualizada el 1 de noviembre de 2026:
**máxima prioridad, desempeño y estabilidad; primero desempeño, después estabilidad.**

- Arreglar primero el desempeño y después la estabilidad. Ambas son obligatorias
  para aceptar o entregar una versión; no compensar una regresión de una con
  una mejora de la otra.
- **Un FPS bajo nunca es aceptable**, aunque los frame times sean constantes.
  La aclaración más reciente del usuario reemplaza cualquier permiso anterior
  para aceptar FPS bajos durante las pruebas.
- En cada cambio ejecutable medir FPS y frame times simultáneamente durante la
  misma corrida. Comparar referencia y candidato con el mismo escenario,
  hardware, resolución, calidad, configuración, estado de caché e instrumentación.
- Registrar la serie de tiempos por cuadro, FPS, percentiles, tirones, duración
  y cobertura. Identificar si la medición corresponde al juego o a presentación;
  no confundir repintados de UI con cuadros nuevos del juego.
- Invalidar un cambio si empeora FPS o frame times. Corregirlo de otra manera
  o retirarlo; no promoverlo solo por pasar pruebas funcionales o evitar cierres.
  Sin medición suficiente de ambos, el cambio sigue sin aceptar.
- Mantener por cada corrida un registro breve de versión/parches, FPS, frame
  times, escenario, objetivo y resultado. Usar el historial como referencia;
  no repetir comparaciones entre builds por rutina. Repetir una referencia
  solo cuando haya una duda concreta que los datos guardados no resuelvan.
- Buen parche: corrige su objetivo y mejora o conserva el desempeño. Mal
  parche: empeora el desempeño o no corrige el objetivo que se pretendía.
  Un diagnóstico o una mejora distinta no demuestran corregido ese objetivo.
- Medir la perturbación de las herramientas. Una prueba con desempeño
  degradado por instrumentación tampoco acredita aceptación del candidato.
- Para el ciclo posterior a v1.0.5, la HTPC con Bazzite es la plataforma
  principal de compilación y pruebas en Linux, por instrucción del usuario del
  11 de diciembre de 2026. Usar una sola sesión de juego a la vez y aislar los
  datos de usuario y la caché de cada prueba.
- Compilar y validar también en la maquinita Windows antes de aceptar la
  versión. El juego requiere autorización del usuario antes de abrirse en
  esa PC. La Ally queda fuera del ciclo hasta nueva instrucción.

Conservar las preferencias globales del usuario sobre controles y glifos por
familia de mando, atribución exclusiva de su trabajo a `djultra64` y releases
normales de GitHub con `prerelease=false` cuando se autorice publicar.

## Resolución interna obligatoria

Directriz expresa del usuario del 11 de diciembre de 2026. La versión tendrá
cuatro presets, cada uno con su lienzo nativo del juego y escala de dibujo 1.
720p = 1280×720, 1080p = 1920×1080, 1440p = 2560×1440 y 2160p/4K = 3840×2160.
El presentador ajusta la imagen resuelta a la pantalla o ventana conservando
la proporción.
No redondear al siguiente multiplicador entero ni sustituirlo por una imagen
inferior reescalada. Verificar dimensiones de targets, viewport, resolves y
fuente presentada; el tamaño de ventana por sí solo no acredita la resolución.
Investigar primero este coste y medir FPS/frame times sin ocultar diferencias
de calidad o carga. No atribuir el límite al hardware sin aislar el trabajo.

## Encuadre y pantalla completa

La resolución del preset debe aplicarse de forma coherente al render3D,
viewport, scissor, presentación, UI/menús y vídeo. Que la ventana cubra la
pantalla no acredita que el contenido la llene. El usuario reportó vídeos
centrados con espacios y juego/menús arriba a la izquierda durante los
prototipos nativos: esos prototipos quedan fuera de aceptación. Verificar
las tres clases de escena a pantalla completa y en ventana; conservar la
proporción y el contenido, sin usar estiramiento final para simular una
resolución interna inferior a la del preset.
