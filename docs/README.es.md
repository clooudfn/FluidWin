[![Disponible en RemadeByAI](https://remadebyai.com/assets/badge/listed-dark.svg)](https://remadebyai.com/apps/fluidwin/)

<details>
<summary>Elegir idioma</summary>

[English](../README.md) · [Italiano](README.it.md) · **Español** · [Français](README.fr.md) · [Deutsch](README.de.md) · [Português (Brasil)](README.pt-BR.md) · [العربية](README.ar.md) · [Türkçe](README.tr.md)

</details>

# FluidWin

**Un Windows 11 más fluido.**

FluidWin es una capa de escritorio gratuita y de código abierto que cambia la forma de abrir aplicaciones, gestionar ventanas e interactuar con Windows 11. Al cerrarla, vuelve la barra de tareas original.

**[↓ Descargar para Windows 11](https://github.com/clooudfn/FluidWin/releases/latest)**

Portable · Sin permisos de administrador · Sin cambios en los archivos del sistema de Windows

[Cómo probarlo](#cómo-probarlo) · [Cómo cerrarlo](#cómo-cerrarlo) · [Novedades de la versión 1.6.0](#novedades-de-la-versión-160)

<p align="center">
  <img src="gif/genio.gif" width="560" alt="Una ventana se minimiza en el dock y vuelve a salir de él">
</p>

**Hecho por una sola persona, por amor al proyecto.** Quería que Windows se sintiera más suave, más vivo y más agradable de usar, así que empecé a rediseñarlo pieza a pieza.

## Qué hace

### El dock

El dock sustituye a la barra de tareas. Muestra tus aplicaciones y, si alguna tiene notificaciones nuevas, añade un número pequeño a su icono. Al final están la pila de **Descargas** (haz clic para ver tus archivos más recientes) y la **Papelera de reciclaje**, a la que puedes arrastrar archivos para eliminarlos.

Deja el puntero sobre una aplicación y verás **vistas previas en directo** de sus ventanas que salen de detrás del icono. Haz clic derecho en una aplicación para acceder a sus **comandos** (ventana nueva, archivos recientes y demás, los mismos que muestra Windows), arrastra los iconos para **reordenarlos** y oculta las aplicaciones que no quieras ver. El dock puede colocarse **abajo, arriba, a la izquierda o a la derecha** de la pantalla (mantén pulsada la tecla **Alt** y arrástralo a otro borde). También tiene botones para mostrar el escritorio y recuperar las ventanas.

Si usas más de una pantalla, lleva el puntero al borde de la otra y el dock se moverá allí.

### La muesca

En la parte superior de la pantalla hay una pequeña muesca que muestra la hora. Cuando hay algo que mostrar, se amplía: el volumen cuando lo cambias, las notificaciones al llegar, la canción que está sonando con sus controles o un temporizador.

<table>
  <tr>
    <td><img src="gif/notch-volume.gif" width="400" alt="El volumen en la muesca"></td>
    <td><img src="gif/notch-notifica.gif" width="400" alt="Una notificación en la muesca"></td>
  </tr>
  <tr>
    <td><img src="gif/notch-musica.gif" width="400" alt="La música en la muesca"></td>
    <td><img src="gif/notch-timer.gif" width="400" alt="Un temporizador en la muesca"></td>
  </tr>
</table>

También tiene un **estante**: arrastra archivos a la muesca para dejarlos ahí temporalmente y, cuando los necesites, arrástralos adonde quieras. Se enciende un puntito si alguna aplicación usa el micrófono o la cámara, y aparece un aviso breve al conectar auriculares o cuando queda poca batería. Haz clic en la canción que está sonando para ir a la aplicación que la reproduce. Si prefieres despejar la pantalla, la muesca puede seguir oculta hasta que tenga algo que mostrar.

### El centro de control

El último icono del dock abre el centro de control. Todo se abre en el mismo panel de cristal: Wi-Fi, Bluetooth, tema oscuro, mantener activo el equipo, modo silencioso (también durante un tiempo determinado), temporizador, micrófono, notificaciones, calendario, tiempo y noticias (tú eliges la ciudad, la fuente de noticias y si usar °C o °F). Puedes elegir ahí mismo una **red Wi-Fi**, y el calendario sigue el de Windows, aunque no sea gregoriano. En portátiles también muestra la batería y la autonomía restante.

<p align="center">
  <img src="gif/centro.gif" width="320" alt="El centro de control se abre desde el dock">
  &nbsp;&nbsp;
  <img src="gif/mixer.gif" width="320" alt="El mezclador de volumen en el centro de control">
</p>

Desde aquí también puedes abrir el **mezclador de volumen**, con el nivel de cada salida de audio y, debajo, un control independiente para cada aplicación que esté reproduciendo sonido. Al lado está el **historial del portapapeles**, con lo último que has copiado.

### Ventanas en movimiento

Las ventanas **se minimizan en el dock** con un efecto Genio y vuelven a salir de él. **Se abren y se cierran** con un pequeño rebote y, al arrastrarlas, se ondulan como gelatina sin que el contenido deje de actualizarse.

<p align="center">
  <img src="gif/gelatina.gif" width="640" alt="Una ventana se ondula al arrastrarla">
</p>

### El menú contextual

En el escritorio y en el Explorador de archivos, el menú del botón derecho reúne todo en un solo sitio: ya no hace falta pulsar «Mostrar más opciones». Incluye las mismas opciones que el menú de Windows, con iconos pequeños, un acceso rápido a **Ejecutar como administrador** y una flecha abajo que muestra las demás opciones al pasar el puntero por encima.

<p align="center">
  <img src="gif/menu-destro.gif" width="560" alt="El menú contextual del Explorador de archivos">
</p>

### Búsqueda y vista general

**Win+Tab** abre la búsqueda de aplicaciones, archivos y carpetas (a partir del índice de búsqueda de Windows), ajustes y cálculos rápidos, mientras una ola de color ilumina los bordes de la pantalla. **Alt+Tab** abre una vista general de todas las ventanas abiertas. Se usa igual que en Windows: mantén pulsado Alt, pulsa Tab para moverte y suelta Alt para cambiar de ventana.

<p align="center">
  <img src="gif/ricerca.gif" width="640" alt="La búsqueda con los bordes de colores">
</p>

### Acoplar ventanas

Arrastra una ventana al borde superior de la pantalla para maximizarla, al borde izquierdo o derecho para que ocupe la mitad, o a una esquina para que ocupe un cuarto. Una vista previa de cristal te muestra dónde quedará y la ventana se desliza hasta su sitio. **Win+Flecha izquierda** y **Win+Flecha derecha** hacen lo mismo desde el teclado. Deja el puntero sobre el botón de maximizar (o pulsa **Win+Z**) para elegir una distribución: dos mitades, dos tercios y un tercio, tres columnas o cuatro cuadrantes. Arrastra una ventana maximizada por la barra de título para sacarla de su sitio, o haz doble clic en la barra de título para restaurarla. El acoplamiento de FluidWin solo sustituye al de Windows mientras FluidWin está abierto (puedes volver al original en **Animaciones**, dentro de los ajustes). FluidWin no puede acoplar las ventanas de las aplicaciones que se ejecutan como administrador.

### Cursores personalizados

Suelta un paquete de cursores (un `.zip`, `.rar` o `.7z`, como los que encuentras en DeviantArt) en la sección **Cursor** de los ajustes. FluidWin identifica qué cursor corresponde a cada función y los aplica mientras está abierto. Al cerrarlo, vuelven los cursores de Windows. También funciona en versiones de Windows en las que los ajustes del sistema no aplican los cursores personalizados.

### Ajustes

Puedes activar o desactivar cada función desde los ajustes, organizados en secciones sencillas. También puedes elegir entre ocho idiomas, cambiar la forma de las esquinas y el aspecto del cristal del dock, y elegir uno de los fondos de pantalla de FluidWin.

<p align="center">
  <img src="gif/impostazioni.gif" width="560" alt="La ventana de ajustes">
</p>

…y mucho más.

## Novedades de la versión 1.6.0

Sobre todo correcciones y ajustes de acabado, además de una biblioteca de juegos y nuevos estilos para los menús y las vistas previas.

- **Biblioteca de juegos** (PR #25 de @CJKaufman): una vista de Juegos que encuentra tus juegos de Steam, Epic, GOG, Xbox, EA app, Ubisoft y Battle.net, con sus carátulas. Activa su botón del dock en Ajustes > **Juegos**; viene desactivado de forma predeterminada.
- **Mejor detección de juegos a pantalla completa** (a partir de la PR #34 de @CJKaufman): reconoce los juegos de tu biblioteca y las ventanas de Unreal, Unity, Source y otros motores, para que el dock no estorbe.
- **La muesca se hace a un lado** (#57): cuando hay una ventana debajo, la muesca se reduce a una línea fina para que puedas ver y pulsar las pestañas del navegador que quedan debajo. Deja el puntero en el borde superior de la pantalla para abrirla.
- **Menús y vistas previas de cristal líquido:** nuevos estilos para los menús contextuales (Gota, Cápsulas, Isla) y para las vistas previas de ventanas del dock (Pedestal, Abanico, Lista), en Ajustes > General.
- **Reloj de 12 horas** (#60).
- **Cerrar aplicaciones en segundo plano** desde el centro de control: primero elige Cerrar; si la aplicación no responde, elige Forzar cierre.
- **Correcciones:** si una actualización mueve una aplicación a otra carpeta, puedes volver a añadirla al dock (#61); el texto en alfabeto latino ya no se invierte en árabe; arrastrar un archivo fuera de la pila de Descargas ya no bloquea FluidWin; el historial del portapapeles ya no vuelve a copiar un elemento al reutilizarlo; las ventanas de cristal se vuelven a dibujar tras un reinicio del controlador gráfico; y se han hecho muchas correcciones pequeñas a raíz de una revisión a fondo del código.
- **Turco:** se pulieron dos textos y se actualizó el README en turco (PR #52 de @bugycugy).

## Atajos de teclado

| Teclas | Función |
|--------|---------|
| Alt+Tab | Vista general de las ventanas abiertas |
| Win+Tab | Búsqueda |
| Ctrl+Win+T | Activa o desactiva «Siempre visible» para la ventana activa |
| Win+Flecha izquierda/derecha | Acopla la ventana activa a una mitad de la pantalla |
| Win+Z | Elige una distribución para la ventana activa |
| Ctrl+Alt+Shift+F12 | Salida de emergencia: cierra FluidWin y devuelve Windows a su estado anterior, aunque FluidWin no responda |

## Cómo probarlo

1. Ve a la **[última versión](https://github.com/clooudfn/FluidWin/releases/latest)** y descarga el archivo `FluidWin-x.y.z.zip` (en **Assets**).
2. Descomprímelo donde quieras y abre `FluidWin.exe`.

Eso es todo. No hay nada que instalar ni que descargar aparte.

> Puede aparecer el mensaje «Windows protegió su PC»: esto ocurre con aplicaciones nuevas que no tienen firma digital. Pulsa **Más información** y luego **Ejecutar de todas formas**.

Necesitas **Windows 11**.

## Cómo cerrarlo

Puedes cerrar FluidWin de cualquiera de estas formas:

- haz clic derecho en un espacio vacío del dock y elige **Salir de FluidWin**;
- ve a **Ajustes**, **General**, **Salir de FluidWin**;
- abre el **centro de control** (el último icono a la derecha del dock) y elige **En segundo plano**, **FluidWin**, **Salir**;
- pulsa **Ctrl+Alt+Shift+F12**, la salida de emergencia. La gestiona un pequeño proceso de FluidWin que se ejecuta por separado, así que funciona incluso si se cuelga: si FluidWin no responde, lo cierra por la fuerza y restaura Windows de todas formas.

Cuando FluidWin se cierra (también si falla o se cierra desde el Administrador de tareas), Windows vuelve a su estado anterior: reaparece la barra de tareas, las ventanas vuelven a verse y a ser opacas, se restauran las animaciones, el acoplamiento, los cursores y el comportamiento de «Siempre visible» de Windows, y se libera el espacio reservado para el dock. FluidWin nunca modifica archivos del sistema de Windows.

Hay una excepción: si activaste las **notificaciones de FluidWin**, los avisos de Windows siguen desactivados hasta que desactives esa opción, ya que Windows solo lee ese ajuste al iniciar sesión.

Desde los ajustes también puedes activar o desactivar cada función. Para quitar FluidWin por completo, ciérralo y borra su carpeta.

## Actualizaciones

Si aquí se publica una versión nueva, FluidWin te avisa la próxima vez que lo abras, con una tarjeta pequeña en la esquina superior derecha. Pulsa **Descargar** y FluidWin descargará la versión nueva desde esta página, comprobará que el archivo coincide exactamente con el publicado, se sustituirá y se reiniciará. Hasta que pulses el botón, no pasa nada. Puedes desactivar la comprobación en **Ajustes**, **General**, **Buscar actualizaciones**.

## Cómo se hace FluidWin

FluidWin es un proyecto desarrollado con ayuda de IA, usando Claude Code.

No escribo personalmente cada línea de código. Mi papel es definir la visión, diseñar la experiencia, tomar las decisiones de arquitectura, fijar los límites del desarrollo, revisar la implementación, probar los resultados y guiar cada iteración hasta que el programa se comporte como quiero.

La IA es la herramienta con la que implemento el proyecto; no es su dueña.

Uno de mis principios de diseño es que FluidWin sea lo menos invasivo posible: funciona sobre Windows, en vez de intentar sustituir o modificar a fondo el sistema operativo.

Creo que se puede hacer software útil con ayuda de la IA si hay una dirección clara, una supervisión cuidadosa, pruebas y responsabilidad personal.

El código fuente es público: cualquiera puede ver cómo funciona FluidWin y juzgar el resultado por su cuenta.

## Conviene saber

- Todavía es una **versión temprana**. La he probado con cuidado en mi PC, pero no en todos los PC del mundo. Si algo no funciona, cuéntamelo en [Issues](https://github.com/clooudfn/FluidWin/issues). Desde **Ajustes**, **General**, **Diagnóstico**, **Copiar**, puedes obtener un informe breve (sin datos personales) para pegarlo allí.
- La interfaz está disponible en **italiano, inglés, español, francés, alemán, portugués, árabe y turco** (puedes cambiar de idioma en los ajustes). Las traducciones a otros idiomas aparte del italiano y el inglés son recientes: si algo te suena raro, dímelo.
- No pide permisos de administrador, no modifica archivos de Windows ni inyecta código en otras aplicaciones.
- Solo se conecta a Internet para consultar el tiempo y buscar ciudades ([Open-Meteo](https://open-meteo.com)), obtener noticias (de las fuentes públicas de ANSA, BBC News, The Guardian o Al Jazeera) y, al arrancar, preguntar a GitHub si hay una versión nueva. No se envían datos personales.

## Para quienes quieran ver el código

Está todo aquí, en C++. Para compilarlo necesitas [MSYS2](https://www.msys2.org) con `mingw-w64-ucrt-x86_64-gcc`. A continuación, ejecuta `compila.ps1`.

## Traducciones

Gracias a quienes han traducido FluidWin: @bugycugy por el turco y @ahmdmusa por el árabe.

## Licencia

[MIT](../LICENSE): puedes usarlo, modificarlo y compartirlo libremente. (c) 2026 Clooudy.

FluidWin es un proyecto independiente, no afiliado a Microsoft.
