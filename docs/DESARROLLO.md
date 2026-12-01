# Bitácora de desarrollo

Lo que se fue haciendo, fase por fase, con las notas de cada herramienta. Lo que busca un jugador está en el
[README](../README.md) y en [INSTALACION.md](INSTALACION.md); cómo funciona el original, en [ANALISIS.md](ANALISIS.md).

## FFBE PSP — Fase 1: visor de unidades

Primer paso del "demake" de FFBE para PSP-3000: ver las unidades del juego animadas en la PSP.
Sirve para confirmar que los sprites se ven bien en la consola y para medir cuánta memoria
ocupa cada unidad, que es lo que define el diseño del motor de batalla.

```
tools/    convertidor y vista previa (Python, en tu PC)
psp/      visor para PSP (C, pspdev)
tests/    pruebas
ejemplo/  muñeco de prueba (no es un asset del juego)
```

## 1. Bajar los datos de las unidades

Los sprites de las unidades vienen dentro de paquetes `VerN_unitNN_common.cpk`, repartidos entre
varios releases de exvius-offline (el último, v0.1.36, **no** los trae). Para tenerlas **todas**:

| Zip | Release | Qué trae |
| --- | --- | --- |
| exvius-data-008.zip | v0.1.35 | 30 paquetes de unidades |
| exvius-data-006.zip | v0.1.35 | 4 paquetes más (uno, `Ver0_unit22`, viene cifrado y se ignora solo) |
| exvius-content-002.zip | v0.1.35 | 13 paquetes corregidos (tienen prioridad) |
| exvius-data-010.zip | v0.1.35 | `native/en/sd/unit/Ver1_unit22.cpk` |

Descomprime todo dentro de una misma carpeta (por ejemplo `C:\ffbe\datos\`). El convertidor busca solo
los paquetes en cualquier subcarpeta y, si un archivo se repite, usa la versión más nueva.

## 2. Convertir y empaquetar

Una sola vez: `pip install pillow numpy`

```
python tools\convert_units.py C:\ffbe\datos C:\ffbe\fbu
python tools\pack_units.py C:\ffbe\fbu C:\ffbe\FFBEPSP\units --max-mb 23
```
El primero crea un `.fbu` por unidad (todas: 3,782 unidades, ~1.9 GB, unos 3 minutos).
El segundo los junta en paquetes `units_NN.pak`, que la PSP lee mucho más rápido que miles de archivos.
El visor acepta `.pak` y `.fbu` sueltos en la carpeta `units`.

Opciones del convertidor:
- `--scale 0.5` (por defecto). Con 0.5 una unidad mide unos 40 px de alto en la PSP.
- `--resample box|nearest|lanczos`. `nearest` deja el pixel art duro, `box` lo suaviza.
- `--ids 100000206 207000117` para convertir solo algunas.

Vista previa en la PC, sin PSP:
```
python tools\preview.py C:\ffbe\fbu\100000206.fbu atk prueba.gif
```

## 3. Compilar el visor

Con Docker Desktop abierto, dentro de la carpeta `psp`:
```
docker run --rm -v "%cd%":/src -w /src pspdev/pspdev make          (cmd de Windows)
docker run --rm -v "${PWD}:/src" -w /src pspdev/pspdev make        (PowerShell)
```
La primera vez descarga el kit de PSP y tarda. Sale `psp\EBOOT.PBP`.

## 4. Probar en PPSSPP o en la PSP

```
PSP/GAME/FFBEPSP/EBOOT.PBP
PSP/GAME/FFBEPSP/units/999999.fbu        (el muñeco de ejemplo/units/)
PSP/GAME/FFBEPSP/units/units_00.pak ...  (los paquetes de pack_units.py)
```
En PPSSPP hay dos formas:
- Copiar `FFBEPSP` a la carpeta de memoria de PPSSPP (normalmente `Documentos\PPSSPP\PSP\GAME\`) y abrirlo desde Juegos.
- O abrir con Load un `EBOOT.PBP` que **no** esté dentro de una ruta `PSP\GAME` (por ejemplo `visor\EBOOT.PBP`
  con `visor\units\` junto). Si la ruta contiene `PSP\GAME` fuera de la memoria de PPSSPP, PPSSPP no lo encuentra.
En la PSP-3000 necesitas CFW (ARK-4 o PRO/LME) para correr homebrew.

## Controles

| Botón | Acción |
| --- | --- |
| ← → | unidad anterior / siguiente (mantener: avanza solo; START + ← →: de 100 en 100) |
| ↑ ↓ | animación anterior / siguiente |
| L / R | zoom 50 % – 200 % |
| X | pausa |
| O | avanzar un cuadro (en pausa) |
| △ | filtro suave / pixel |
| □ | ocultar textos |
| SELECT | sentido del giro de las piezas |
| HOME | salir |

## Ya confirmado con unidades reales

- Formato de las animaciones (cgg/cgs) y de los paquetes CPK, incluida la compresión CRILAYLA.
- Orden de capas: la primera pieza de cada pose va encima.
- La versión `.fbu` se ve igual que el original a la misma escala (diferencia media < 0.4/255 por la paleta de 256 colores).
- Peso por unidad a escala 0.5: 280 KB – 1.1 MB. Un grupo de 6 cabe de sobra en los 64 MB.

Por confirmar: el sentido del giro. Solo afecta algunos efectos que giran; si alguno se ve torcido
contra el juego, prueba con SELECT.

## Pruebas (opcional)

```
python tests/make_synthetic_unit.py /tmp/syn
python tools/convert_units.py /tmp/syn /tmp/out
python tests/compare_fbu_source.py /tmp/syn /tmp/out 999999 0.5
gcc -std=gnu99 -Ipsp/src tests/host_check.c psp/src/fbu.c psp/src/anim.c -o host_check
```

Los assets son de Square Enix. Convierte tu propia copia y no compartas los `.fbu`.

---

# Fase 2 — Misiones y batalla

`psp/battle/` compila un segundo EBOOT ("FFBE PSP - Batalla"): menú de misiones reales y batalla por turnos
con el diseño horizontal (enemigos a la izquierda, grupo de 6 a la derecha, panel HP/MP/LB en la columna derecha).

Al arrancar sale el **menú de misiones**: Mundo → Región → Mazmorra → Misión. La ruta elegida queda en la barra
lateral izquierda; la lista, a la derecha, con el fondo de la mazmorra o misión detrás. ✕ entra o empieza la misión,
○ vuelve, ←→ salta de página. Las misiones superadas llevan `*` y se guardan en `save.dat`.

Cada misión trae **sus oleadas reales**: en cada una se sortea el grupo de enemigos con los pesos del juego, cada
monstruo aparece en su posición con sus estadísticas y habilidades de esa batalla, con el fondo de esa oleada.
HP, MP y LB se mantienen entre oleadas; las de jefe muestran JEFE. Al ganar la última: MISIÓN SUPERADA.
SELECT huye al menú; tras una derrota, △ reintenta.

**Inicio.** Al arrancar sale el inicio con la barra lateral: Misiones, Grupo, Equipo y Tienda, y a la derecha el
grupo con su nivel y estadísticas, el gil y las misiones superadas. ○ en cualquier menú vuelve aquí.

**Equipo.** Cada unidad tiene 6 huecos (mano derecha, mano izquierda, cabeza, cuerpo y 2 accesorios) y solo acepta
los tipos que permite el juego (por ejemplo, Lasswell lleva cascos pero no sombreros). Las armas a dos manos
dejan libre la izquierda. El equipo suma sus estadísticas y resistencias, da su elemento y variación al ataque
normal, puede causar estados al golpear y puede otorgar una habilidad (p. ej. una pieza que da Protect).

**Tienda.** Los pueblos se abren al superar la misión de la historia que los desbloquea; cada uno vende el equipo
y los consumibles de sus tiendas originales (987 artículos). ✕ compra, △ vende. El gil sale de los monstruos
derrotados y algunos sueltan equipo (botín real del juego). Partida nueva: 3000 gil, 5 Pociones, 2 Éteres y 2 Colas
de fénix.

**Guiones de batalla y límite de turnos.** Las peleas con guion (BattleScriptId de la fase, o el de la pelea de
escenario) muestran sus diálogos del juego original en un recuadro: al preparar e iniciar la oleada, al ganarla,
al morir un monstruo concreto o al bajar su HP de cierto %. ✕ pasa el mensaje y START lo salta si el guion lo
permite; la pelea espera mientras tanto. También corren, como en `BattleScriptCmd::init` del juego, los
comandos que cambian la pelea: monstruo inmortal (8/18), piso de HP (22/23), terminar la pelea como superada
(13), curar o dañar a un monstruo un % (15/20), restaurar al grupo (21) y cambiar el sprite de un monstruo (11);
y las condiciones de derrota (6), bandera de IA (7) y turno (8). Faltan los de música/sonido, sacudir la
pantalla, mover monstruos, efectos de campo, tutorial e invitados. scripts.dat no se carga entero: solo la tabla
de guiones; el de cada oleada se lee del disco al empezarla (cargarlo todo dejaba sin memoria a la PSP). Las fases con TurnLimit muestran "Turno X/Y" (amarillo desde el 80 %, rojo al llegar); en el juego
original el límite solo se muestra (`BattleScene::getTurnLimit` es 0 y nadie más lee el campo), no hace perder.

**Habilidades pasivas.** Cada unidad tiene las pasivas que aprende su serie hasta su rareza y nivel, más las que dan
las piezas puestas (en Equipo, △ muestra la lista; las del equipo van en verde con "+"). Como en el juego
(`BattleUnit::getTotalAtk` / `getTotalUnitAtk`): estadística = base × (1 + % de pasivas) + fijos de pasivas +
equipo × (1 + % de doble mano). El % de pasivas por estadística (tipo 1, más el tipo 6 por categoría de equipo y
el 74 por pieza concreta) llega como mucho a 400; doble mano (13 ATK, 70 MAG) solo con una única arma en las manos
(modo 0 arma a una mano, 1 cualquiera, 2 a dos manos) y hasta 400. Los buffs y debuffs suben solo la estadística
base, no el equipo (en el original su % se suma al de las pasivas). Killers (11): % por raza (máx. 300) y el daño
sube la media del % sobre las razas del objetivo (`BattleCalc::calcDamageResist`). También: resistencias a
elementos (3) y estados (2), esquiva física (22), MP por turno (32), cristales de LB por turno (33), +% de
cristales (31) y +% de daño del LB (68). Doble empuñadura (14): con la pasiva (o una pieza que la dé), la mano
izquierda acepta un arma a una mano de las categorías que permite (sin lista = cualquiera); 69 sube un % del equipo
con dos armas. Con dos armas el ataque normal da un golpe con cada mano y cada golpe usa solo el ATK de su arma
(`BattleUnit::getTotalAtk` resta la otra mano; en el LB, la más débil). Las habilidades y magias que conoce cada
unidad salen de la misma tabla de aprendizaje (rareza y nivel), no de una lista fija. Contraataques
(`BattleUnit::getCounterAttackData`): 12 físico y 41 mágico (%, habilidad, máximo por turno; responden con el ataque
normal), 49/50 (%, tipo de acción, habilidad, máximo); al recibir daño de un enemigo se prueba cada uno y el primero
que sale responde al atacante, sin gastar MP. Cubrir (`BattleUnit::getDefendParamList`): 8 físico y 59 mágico
(sexos del aliado — `DefendData::isCheckSex`: 0 todos, 1 mujer, 2 hombre —, HP% del aliado, reducción mín./máx.,
%); ante un ataque enemigo a un solo objetivo, otro miembro con la pasiva recibe el golpe con el daño reducido. El
tope de % de pasivas es 600 en unidades NV+ (`UnitMst::isNvp`, NvType 2). Para probar contraataques y cubrir sin
depender del azar: `make EXTRA_CFLAGS=-DPASSIVE_TEST` (siempre salen). Faltan:
auto-pociones, materia (ranuras), y los tipos de habilidades mejoradas/turnos dobles.

**Materia.** Cada unidad tiene las ranuras de materia de su UnitMst (MateriaCnt 19ykfMgL, hasta 4); en Equipo
aparecen bajo los accesorios. Como `UnitEquipUtil::checkUnitEquipMateria`: no se repite la misma materia en una
unidad, la de magia exige que la afinidad de la unidad (5VtY0SIU: blanca, negra, verde, azul) llegue al rango de la
magia, la de habilidad con dueño (AbilityMst LimitOwner 6p90IFnC) solo la lleva esa serie, no se pasa del máximo de
su grupo en MateriaLimitMst, y la de la ranura extra (EquipSlotType 1) no entra en las 4 normales. La materia de
pasiva suma su pasiva; la de magia o habilidad activa la añade a la lista de habilidades. Se compra en las tiendas
que la venden (24 artículos de tipo 22) y cae de algunos monstruos (botín tipo 22). save.dat pasa a FSV5 (lee FSV4).

**Habilidades activas completas.** battle.dat traía solo las habilidades con Af2Pc0Jz == 1, que es MoveType, no
"activa": faltaban ~93 % de las habilidades de las unidades. Ahora entran todas las de CommandType != 1 (50,363
habilidades, 14.3 MB). Para que quepa, el EBOOT pide la memoria grande de la PSP-2000/3000 (PSP_LARGE_MEMORY = 1,
MEMSIZE = 1; antes MEMSIZE = 2, que PPSSPP no tomaba): ahora quedan más de 48 MB libres. Las que tienen efectos aún
no programados salen en gris ("efecto aún no implementado").

**Más efectos de habilidades (21 nov 2026).** Las habilidades de unidades sin efecto programado bajaron de 10,375 a
5,418. Nuevos, con las reglas sacadas de libgame.so:
- **Enfriamiento (tipo 130, 2,246 habilidades).** p3 = "a:b". Al empezar la batalla espera max(0, a − b) turnos
  (`BattleUnit::setInitSkillIntervalData`); al usarla espera a turnos y el turno en que se usó no cuenta
  (`callSkillFromSkill` la guarda con decTurn = false; `decSkillIntervalTurn` en `exitTurn`). Así "2:0" se usa por
  primera vez en el turno 3 y luego cada 3 turnos, como dice su texto. Lo que se ejecuta es la habilidad p1. En el
  menú sale en gris con los turnos que faltan, p. ej. "Limit Braver (2T)". El enfriamiento sigue entre oleadas.
- **Grandis (157)**: p3 usos por batalla de p4; el menú muestra "usos/máximo".
- **Killers temporales (92 físico / 93 mágico)**: "raza&%" ×8, p9 turnos; se suman al killer de las pasivas
  (`BattleUnit::getActTribeSpAtk`).
- **Menos daño de razas (153/154)**, **resistencia a estados (7)**, **llenado de LB (63)**, **daño de LB (120)**,
  **MP por turno (30**: (base p3 + variación p1) / turnos p4**)**.
- **Barrera de HP (127)**: absorbe el daño antes que el HP y se rompe al agotarse (`BattleUnit::checkBarrier`).
- **Lázaro (27)**: al caer, revive con p1 % de HP.
- **Espejismo (54)**: esquiva p1 ataques físicos enteros (-1 = sin límite).
- **Provocar (61)**: los ataques a un solo objetivo van con p1 % al que provoca.
- **Daño fijo (41)** y **% del HP actual (9)**: sin cadena, killers ni resistencias.
Cada efecto nuevo del mismo tipo y raza/estado reemplaza al anterior, como `BattleUnitBuffList::set`.

**Segunda tanda (21 nov 2026)**, sin efecto bajaron de 5,418 a ~4,600:
- **Más daño elemental (149)**: `BattleCharacter::getElementDamageCoefficient` por cada elemento de la acción
  (habilidad/LB usa los de habilidad, magia los de magia, híbrido ambos), dividido entre el número de elementos;
  `BattleCalc::applyElemDamageUp`: daño × (1 + % / 100). No cuenta en el ataque normal.
- **Habilitar habilidades (100)**: las habilidades de p2 se añaden al final del menú esos turnos (contando el
  actual) y con sus usos. Probado: Mix de Fina añade Sunburst, Hazardous Shell e Hyper NulAll.
- **Robar (37)**: `MonsterUnit::stealItem`. Los objetos raros/únicos se reparten 100 / n.º de objetos × cuántos
  hay (+ pasiva 16); se elige uno y se tira su % (+ pasiva 16; + p2 en raros); lo robado ya no se puede volver a
  robar. Probado: Fina roba "Scripture of Time" a un Goblin Mage.
- **Daño al MP (10)**, **efecto al azar (29**: una habilidad de la lista según su %**)** y **curar % del HP
  máximo (26)**.
- **Botín**: ahora caen también los materiales (tipo 20 de F_ITEM_MST que algún monstruo suelta o se roban,
  como Scripture of Time; antes solo equipo y materia) y las tiendas venden los materiales que tienen.
  items.dat guarda la clase de cada fila (0 botín, 1/2/3 robar normal/raro/único).
- La pasiva 86 (reduce enfriamientos) no la tiene ninguna pasiva de los datos, así que no hace falta.
**Tercera tanda (21 nov 2026)**, sin efecto bajaron a ~3,000:
- **Lanzamiento múltiple (98 con p3 = -1)**: tras usarla, la unidad lanza p1 habilidades más de la lista (p4) en
  el mismo turno; el menú muestra "Multiple: N mas" y deja en gris las que no están; p8 = 1 no deja repetir.
  Probado: Blade Temperament → Battle - Full Slash y Battle - Multislash seguidas.
- **Esconderse (53)**: la unidad sale del campo p1..p2 turnos; no la atacan ni actúa y vuelve sola. Probado:
  Hide (3-5 turnos) → fuera los turnos 3-5, de vuelta y lista en el 6.
- **Habilidades reforzadas (136)**: + modificador (p4) a las de la lista (o a una clase: p2 1 físicas,
  2 mágicas, 3 híbridas, 4 otras) por p5 turnos.
- **Cubrir por habilidad (96)**: como la pasiva de cubrir (p3..p4 reducción, p5 %, p2 sexo, p9 físico/mágico/ambos).
- Una habilidad puede llevar hasta 40 efectos (antes 8): las listas largas de 98/136 ya caben.
**Cuarta tanda (21 nov 2026)**, sin efecto: ~2,770:
- **Daño según otra estadística**: en el original quien llama a `BattleCalc::calcAttack`/`calcMagic` le pasa la
  estadística del atacante (`getTotalDef`, `getTotalMnd`…); la del objetivo sigue siendo DEF (físico) o SPR
  (mágico). 102 = DEF (modificador p3), 103 = SPR (p3), 43 = ATK, 72 = MAG, 126 = la de p1 (1 ATK, 2 DEF, 3 MAG,
  4 SPR). Antes 102 no hacía nada y 103 usaba MAG. Vale también para los monstruos.
- **Daño que crece (72, 126)**: el primer uso pega con el modificador base; cada uso siguiente en la batalla suma
  el aumento (72: p4; 126: p5) hasta p6 − 1 / p7 − 1 veces. Probado: Gear-up (20 % + 100 por uso) 23 → 118.
- **Salto (52)**: la unidad sale del campo p3..p4 turnos y al volver cae sobre el objetivo (o uno al azar) con
  daño físico de modificador p5, sin gastar MP. Probado: Jump → "OCU" un turno → cae con 197 de daño.
Pendiente: barra de moral (124 evocación, 159 y 89: hechos, ver más abajo).

**Combos (99, 21 nov 2026).** Como `BattleBranchSkill::validateBranchSkill`: p1 tipos y p2 lista "id&id…" (2 =
habilidad, 1 = magia), p4 la habilidad reforzada, p6 la normal. Si la última acción de la unidad en esta oleada
(`initAction` → `setLastSkillId` con `getWaveBattleOrder`; el ataque normal la deja en 0) fue una de la lista, el
menú muestra y usa la reforzada; si no, la normal. En la PSP: EF_BRANCH (28) y EF_BRANCH_IDS (29), Actor.last_skill
/ last_menu / last_wave. Habilidades aprendidas sin efecto: 393 de 11,094 (antes 599).
Probado en PPSSPP (-DEFFECT_TEST, Fina con Chocobo Boost, Chocobo Dive y Crushing Fist): al empezar sale "Chocobo
Dive"; tras usar Chocobo Boost, el turno siguiente sale "Chocobo Boost Dive" y se lanza esa; en la oleada nueva
vuelve a "Chocobo Dive". Con Raging Fists → Crushing Fist, la oleada nueva también vuelve a la normal.

**Daño según la moral y efectos sin uso en este cliente (21 nov 2026).**
- 1016 "daño según la moral": p1 modificador, p2 tipo (1 físico, 2 mágico, 3 híbrido), p3 estadística (1 ATK,
  2 DEF, 3 MAG, 4 SPR; 0 la normal). `procCommand` solo suma p4 por cada p5 % de diferencia de moral (hasta p6,
  p7 = cuándo) si `MoraleBarManager::isEnabled`; sin barra de moral es un daño normal de modificador p1.
- 1015 (recuperar moral) no hace nada sin barra de moral. 1014 ("Magnus": cargas por batalla) con menos de 9
  parámetros no lo lee `procCommand` y `SkillMstBase::isLimitBulletSkill` solo reconoce el 157: en este cliente
  no limita nada. Las habilidades que solo traen eso ya se pueden usar (sin efecto, como en el original).
- La barra de moral solo existe en 185 misiones de F_MORALE_MISSION_MST; en los datos de la PSP hay 5 (The Empress
  from Beyond, 5 dificultades). Falta programarla.
Probado en PPSSPP (-DEFFECT_TEST con Hot Shot, Piercing Punch y Legendary Heroine en Fina): Hot Shot mata al
murciélago y llena LB; Piercing Punch (mágico, MAG, 8000) hace 29,675; Legendary Heroine se puede elegir.

**Evocación (124) y daño de invocación del original (21 nov 2026).**
- 124 (`BattleCommand::procCommand`, caso 124): d1 = `BattleCalc::calcMagic` con el MAG y modificador p8; d2 =
  `calcMagic` con el SPR (`getTotalMnd`) en lugar del MAG y modificador p9; p10 "a:b" (cada uno ≤ 100; vacío =
  50:50); total = int(d1 · a %) + int(d2 · b %). Después × (100 + `getBeastStatusUpPer`) % y × (100 +
  `getBeastDamageUpCoefficient`) %, pasivas de "evocación" que aún no están (= 0). p5/p6 = cristales (revise).
  337 habilidades: 100:0 (241), 50:50 (53), 0:100 (40), 60:40 (3). Cuenta como mágica (animación, cristales de LB,
  condiciones de la IA). En la PSP: SK_EVOKE (10), mod = p8, heal_base = p9, heal_mod = a | b << 16.
- Invocación: antes era una aproximación (S = ((ATK+MAG)/2 + (DEF+SPR)/4)/100) y el tipo 79 no hacía nada (Ifrit,
  Titan, Odin y otras 13 habilidades de esper). Ahora como `BattleCalc::calcBeastMagic` (80: f0 = p6, f1 = p7) y
  `calcBeastAttack` (79: f0 = p7, f1 = p8), con las stats del esper (en centésimas, tal cual en
  F_BEAST_STATUS_MST) y su nivel:
  - mágica: S = (int)(0,5·f0/100·ATK + 0,5·f0/100·DEF + f0/100·MAG + f0/100·SPR), contra el SPR del objetivo;
  - física: S = f0/100·ATK + f0/100·DEF + 0,5·f0/100·MAG + 0,5·f0/100·SPR (sin redondear), contra la DEF;
  - daño = f1/100 · S² · (1 + nivel/100) / máx(1, DEF o SPR) · rand(85..100)/100 · resistencias elementales.
- Habilidades aprendidas sin efecto: 340 de 11,094 (antes 393).
Probado en PPSSPP (-DEFFECT_TEST con g_evo = 10, Fina con Lamian Naga, Chaos Wave y Summon Burst): Lamian Naga
sin barra avisa "Barra de invocacion insuficiente"; Chaos Wave (MAG 4800, 100:0) hace 48,235 a la Tarántula; Summon
Burst (SPR 5300, 0:100) hace 17,784 a un murciélago; Siren (Nv 1) mata a la Tarántula.

**Más daño de ruptura según el arma (159, 22 nov 2026).** En `BattleUnit::procCommand` (comparación directa
`cmp 0x9f`, fuera de las tablas de saltos): p1 tipos de arma "t&t…", p2 %, p3 estadística (1 ATK, 2 DEF, 3 MAG,
4 SPR), p4 modificador, p5 precisión (vtable 0x108 del BattleActionStatus; 0 en todas). Por cada tipo de p1:
`BattleActionStatus::setReviseBreakDmgPer(tipo − 1, p2)`; luego **siempre** `BattleCalc::calcAttack` (contra DEF)
con la estadística p3. En `calcBreak`, por cada tipo de arma con puntos: si el revise de ese tipo es ≥ 1, puntos +=
puntos × mín(revise, 3000) / 100 (`CommonUtils::calcPercent`), antes de dividir por RHe/100. Son habilidades de
modificador 100 % pensadas para la barra de ruptura (casi todas +400 %). En la PSP: efecto EF_BREAK_UP (30) con la
máscara de tipos y el %; `break_revise` en `break_hit`. Habilidades aprendidas sin efecto: 309 de 11,094 (antes 340).
Probado en PPSSPP (-DEFFECT_TEST con un aviso "BRK n"): contra Necrolizard, el Lasswell de la katana (tipo 4) baja
5 puntos con un ataque normal y 25 con Lethal Mind (katana, +400 %); el otro Lasswell, sin katana, 0.

**Resistencia a bajas (89) y DebuffResists de los monstruos (22 nov 2026).** El tipo 89 activo (8 parámetros; el
de 6 es la pasiva de stats fijos) pone los buffs 95..100 con p1..p6 (ATK, DEF, MAG, SPR, paro, encanto) por p7
turnos (`procCommand`, tabla 43-143). `BattleUnit::getDebuffResistPer(i)` = DebuffResists del monstruo
(F_MONSTER_PARTS_MST **Rcqa1Zt7**, "ATK,DEF,MAG,SPR,paro,encanto,berserk") [i] + la suma de los buffs 95 + i. Se usa:
- al poner una baja de ATK/DEF/MAG/SPR (`BattleUnitBuffList::set`, buffs 5..8 / 43..46): `judgePercent(resist)`;
  si sale, la baja no se pone;
- en el paro (88): probabilidad = p1 − calcPercent(p1, resist 4) contra `getRandom(1, 100)`;
- encanto (60, resist 5) y berserk (68, resist 6) usan los suyos, pero esos efectos aún no están.
Antes la PSP no leía Rcqa1Zt7: 10,743 de 17,147 partes de monstruo tienen alguna resistencia (5,917 con paro,
encanto y berserk al 100 %, muchos jefes con bajas al 100 %), así que Stop o Break funcionaban donde el original
no. battle.dat pasa a **FBD6** (registro de unidad/monstruo de 264 B: + 8 B de DebuffResists); `mission_assets.py`
lee los dos. Habilidades aprendidas sin efecto: 285 de 11,094 (antes 309).
Probado en PPSSPP (-DEFFECT_TEST con Stop y Full Break en los Lasswell): en Grandshelt Catacombs - Exploration,
Stop (100 %) contra Architeuth (paro 100 %) sale "NULO" en sus 4 partes; Full Break a un Tentacle (0 %) le pone
ATK-, DEF-, MAG- y SPR-.

**Quinta tanda (22 nov 2026): SpResist, muerte instantánea, cantos, encanto y salto activado.** Habilidades
aprendidas sin efecto: 184 de 11,094 (antes 285).
- **SpResist de los monstruos (zPu2iUK8, "tipo[:%],…")**: al empezar `BattleUnit::procCommand`, si el objetivo
  resiste el **ExecuteType** de la habilidad (J35nicFV: 1 muerte, 2 gravedad/% del HP, 3 drenar, 4 daño al MP,
  5 robar, 7 revivir), `checkSpecialResist` (suma de % ≥ getRandom(1, 100); sin % = 100) y la acción no le hace nada
  (sale "NULO"). 11,855 partes resisten la muerte y 11,789 la gravedad: antes Gravity funcionaba con todos.
  ExecuteType va en los 4 bits altos de las banderas de cada habilidad; battle.dat pasa a **FBD7** (registro de
  unidad/monstruo de 272 B: + 8 B de SpResist).
- **35 muerte instantánea**: getRandom(1, 100) ≤ p1 → `setDamageDec` tipo 7 (quita todo el HP).
- **112 muerte o daño**: si no resiste la muerte (checkSpecialResist(1)) y sale p2 %, quita p3 % del HP; si no,
  daño físico de ATK con modificador p1 que ignora p4 % de la DEF.
- **58 canto** (Hero's Rime…): `setStatusBuff(estadística, p1..p4, tipo 5, p5 turnos)`; los buffs de tipo 5 se
  **suman** a los normales (`BattleUnitBuffList::getAtkUpPer` suma todos los tipos menos el 7). El que canta recibe
  el buff 48 (no actúa ni esquiva) esos turnos; si cae, se quitan sus cantos (`addSingRecoverList`).
- **56 canto de curación**: `calcMagicTurnRecover(base p3, variación p1, p4 turnos)` como buff 20 de tipo 5;
  curación por turno = (base + variación) / turnos (si p4 = -1, sin repartir).
- **60 encanto**: p2 % − calcPercent(p2, getDebuffResistPer(5)) por p1 turnos. Monstruo encantado: ataca a otro
  monstruo; unidad del grupo encantada: no se controla y al terminar el turno ataca a un aliado.
- **134 salto activado**: como el 52 pero `setSkillJump(…, true)` (`isWaitDown`): pasados los turnos queda arriba
  ("LISTO") hasta que el jugador pulsa ✕ con esa unidad; entonces cae.
Probado en PPSSPP (-DEFFECT_TEST con Dragoon Dive, Paean, Hero's Rime, Gravity, Death y Northswain's Strike en
los Lasswell): contra Architeuth (SpResist 1,2) Gravity y Death salen "NULO"; Northswain's Strike a un Steel Bat
"MUERTE"; Hero's Rime pone "CN" a todo el grupo y "CANTA" al que canta, que no actúa 3 turnos; Paean pone "RG";
Dragoon Dive deja al Lasswell "OCU" esperando y con ✕ cae con 1,079,984 de daño.

**Sexta tanda (22 nov 2026): curación fija, LB a otro, estado al azar, acumular, ataque retardado y conversión.**
- **65 curación fija**: p1 HP y p2 MP (`BattleCalc::calcRecover`, sin fórmula de SPR/MAG).
- **31 confiar el LB** (Entrust): pasa al objetivo `getPercent/calcPercent` de la barra de LB del lanzador y la deja
  a 0.
- **34 estado al azar** (Pandora's Box): `ValidateCmdRandomBadState` hasta 500 intentos de elegir uno de la lista
  que el objetivo no tenga ni resista.
- **20 / 90 acumular** (Store, Magic Boost): suma ATK (20) o MAG (90) por turno hasta el máximo; la misma habilidad
  sigue sumando y otra distinta empieza de cero. El ATK acumulado se gasta en el siguiente ataque normal y el MAG en
  la siguiente magia (`loopAction`); si un turno no se renueva se pierde (`exitTurn`).
- **13 ataque retardado** (Covering Fire): "ESPERA" y a los p1 turnos el lanzador ataca solo (`TURN_WAIT_PARAMS`),
  al mismo objetivo o, si la habilidad es de área, a todos.
- **169 conversión**: gasta HP (p4 % del actual) o todo el MP y el modificador pasa a ser p2 × lo gastado.
- 72 / 126 con aumento pero sin modificador base ya no se descartaban: el primer uso pega con el aumento.
Probado en PPSSPP: Pandora's Box puso PET/SUE; Covering Fire "ESPERA" y golpea al turno siguiente; Store llevó el
ataque normal siguiente a 2,606; Ice Onslaught (gasta todo el MP) le hizo 85,243 a Belmodar.

**Séptima tanda (22 nov 2026): huida, raza, autodestrucción, berserk, reflejo y resistencia al daño.** Habilidades
aprendidas sin efecto: 79 de 11,094. Esta vez también se miró qué usan los **monstruos** de cada mundo: en el 1
(Grandshelt / Lanzelt…) 26 monstruos se autodestruyen (Bombas) y varios reflejan magia.
- **22 daño contra una raza**: ataque físico; si el objetivo es de la raza p1 (`BattleUnit::isTribe`) el modificador
  es p4, si no `getDefaultAttackCoefficient` (100).
- **51 huir** (Escape; 43 habilidades de monstruo): getRandom(1, 100) ≤ p1. Del grupo: `BattleParty::readyEscape`,
  se deja la misión (sin recompensas) salvo que la misión no lo permita (`MissionMstList::parseObject`: fV4Jn13q
  "x:y:huida:objetos…", [2] = `setEscapePermit`; 46 misiones lo prohíben, guardado en el bit 15 de `bosses` de
  missions.dat). Un monstruo que huye se va de la pelea y no da recompensas ("HUYE").
- **39 autodestrucción**: el lanzador pierde p2 % de su HP (p1 = 0 actual, 1 máximo; si no le alcanza muere con
  p5 = 1, si no queda en 1) y el objetivo recibe p4 % de la base p3 (0/1 HP actual/máximo del lanzador, 2/3 los del
  objetivo) como daño fijo (sin defensa ni elementos); con p6 = 0 no puede matar. La base es el HP al empezar.
- **68 berserk** (buff 53): 100 − calcPercent(100, `getDebuffResistPer(6)`) %, p1 turnos (-1 siempre) y + p2 % ATK.
  La unidad no se controla y ataca sola a un enemigo al azar; el monstruo ataca a uno del grupo al azar ("BER").
- **86 reflejo** (buff 60, "p1,p2", p3 turnos): en `BattleUnit::procSkill`, si la habilidad se refleja
  (SpFunctionInfo 7irj9hAb[1], `isSpFunctionValid(1)`; Libra y Dispel no) y el objetivo tiene reflejo con veces ≠ 0,
  va a una unidad al azar del bando contrario al del objetivo (`getOtherParty`), con p1 % del daño (`setReflecPer`);
  cada rebote gasta una vez (p2, -1 sin límite). Los efectos de la habilidad también van a donde rebotó ("REF").
- **115 / 116 anti-físico / anti-mágico** (buffs 205 / 206, p1 %, p3 turnos; p2 = se puede disipar): y la
  resistencia propia de cada parte de monstruo (MonsterPartsMst f67khsQZ físico / Q1qLbx93 mágico,
  `MonsterUnit::getTotalPhysicsResist`). En `BattleCalc::calcDamageResist` el tipo de ataque de la habilidad
  (Isb1GDe2: 1 físico, 2 mágico, 3 los dos; ataque normal = físico) da la lista y el daño baja la media entera de
  esas resistencias. Con 100 % sale "AF" / "AM" en el monstruo. El tipo de ataque va en las banderas de cada
  habilidad (0x08 físico, 0x80 mágico); las resistencias del monstruo en bytes libres del registro (sin cambiar FBD7).
- **85 lanzar fuera del campo** (Snort, Pistol Shot…; monstruos): getRandom(1, 100) ≤ p1 → el objetivo sale del campo
  p2 turnos (`BattleUnit` +0x570 turnos, +0x576/+0x577; `initTurn` los baja) o, con 0, el resto de la pelea ("FUERA");
  si está saltando no le pasa nada. Quien queda fuera para siempre ya no cuenta para ganar o perder. Sin probar en
  PPSSPP (hace falta un monstruo que lo use).
- El ataque retardado (13) de área ya pega a todos (antes solo a uno).
Probado en PPSSPP (Inferno Hollow - Entrance, -DEFFECT_TEST): una Bomba al 40 % usa Self-Destruct, pierde sus 527 HP
y Fina recibe 527; Beast Stalker acaba con el Barbarus de un golpe; Reflect pone "REF" (Flames de la Bomba no se
refleja: su SpFunction[1] es 0); Escape → "HUIDA" y vuelve a la lista de misiones. Falta ver un rebote de
reflejo con una magia que sí se refleje.

**Refuerzos (tipo 87, 24 nov 2026).** `procCommand` caso 87: getRandom(1, 100) > p4 → no pasa nada; si no, por cada
DispOrder de p2 ("a:b", `parseIntList`) `MonsterParty::callReinforceMonster(n)`: del grupo de la pelea
(`BattleState` +0x70 → `BattleGroupMstList`) toma las filas con InitialDisp (WJdBp9f0) = 0, DispOrder (Z0EN6jSh) = n
(0 = cualquiera), llamadas < CallMax (m9BvFk2X) y sin nadie vivo en ese puesto (`getBattleUnitWithDispOrder`); elige
una al azar y la pone en el campo. p3 = texto si no vino nadie (en el original japonés; aquí "NADIE VINO"),
p5 = efecto visual. missions.dat guarda ahora esos refuerzos: 137 grupos; `MsGroup.reserves` cuenta cuántos hay
detrás de los presentes, cada uno en dos registros (monstruo, x, y) y (DispOrder, CallMax, 0); `mission_assets.py`
también empaca sus sprites (en Lapis ya estaban todos). En la PSP: `spawn_enemy()` (lo mismo que al cargar la
oleada, con sus partes) y un hueco libre en `g_enemies` (al final o uno ya muerto). Probado en PPSSPP (Grandshelt
Catacombs - Exploration, oleada 3 contra el Giga Rat, con "Feel the animosity!" puesto en Lasswell con
-DEFFECT_TEST): aparece "REFUERZO" y un Stunner entra en la lista y en el campo; repetirla con el puesto 5 ocupado
da "NADIE VINO". Ojo: ese Giga Rat tiene 6.6 M de HP y acaba con el grupo de prueba en un turno; es así en los
datos.

**Cristales de LB e invocación como el original (21 nov 2026).** Antes la barra de LB subía 150-250 por ataque y
50 al recibir golpes, y la de invocación (EVO) +4 % por acción: eran aproximaciones. Ahora, como `DamageData::update`:
- Cada golpe del grupo a un monstruo tira por cristales: físico = DropCheckCnt de la unidad (UnitMst DjNRx0d6,
  2-12 tiradas), mágico = 1, híbrido = 3. LB: 35 % + ajuste de la habilidad (tipo 1 p4); invocación: una tirada de
  10 % + ajuste (tipo 1 p5); × 1.5 si el golpe lo remata. Cada monstruo suelta como mucho LbDropLimit /
  SummonDropLimit cristales (MonsterPartsMst h8V3AzqP, casi siempre 5000:5000 o 200:200).
- Cada cristal de LB va a una unidad viva al azar y suma 100 puntos (1 cristal; + % de la pasiva 31 y del buff 63).
  Recibir golpes ya no da LB (el original no lo hace).
- La barra de invocación cuenta cristales de 0 a 10 (`BattleParty::addSummonCrystal`, solo si hay esper); el
  esper se invoca con la barra llena (`isFullSummonp`).
- Habilidades que gastan barra (ConsuingElem "1:N", p. ej. las de evocación) o LB ("2:N" en puntos) ya la gastan
  y no se pueden usar sin ella.
passives.dat pasa a FPS3 (DropCheckCnt en la unidad y los límites de cristales en la tabla de monstruos).

**Efectos de campo (160, 21 nov 2026).** Como `BattleFieldEffectAreaList` del original:
- Las habilidades de tipo 160 (300 habilidades, 33 LB y 88 de monstruos) ponen un campo de BattleFieldEffectMst
  en el lado de su objetivo: en el grupo si apuntan a aliados, en los monstruos si apuntan a enemigos. Hay uno por
  lado y uno nuevo reemplaza al anterior. El comando 30 de los guiones (65 guiones) pone uno en todo el campo, sin
  fin de turnos.
- Pierden un turno al terminar el turno de su lado; -1 turnos = sin fin. Siguen de una oleada a otra.
- Cada parámetro es "grupo&monstruos" o un valor para los dos. Tipos: 1 ATK/DEF/MAG/SPR % (se suma al % de los
  buffs), 2 resistencia elemental, 3/4 HP/MP/puntos de LB al terminar/empezar el turno del lado, 5 evasión física,
  7/8 daño físico/mágico % (híbrido = media), 9 daño de LB, 10/11 daño físico/mágico de cada elemento (media
  entre los elementos de la acción, junto al del tipo 149), 12 daño de LB por elemento, 13 daño del salto.
- Arriba a la derecha sale cada campo activo: "Campo grupo 3T" (amarillo), "Campo enemigo" (rojo) o "Campo"
  (todo el campo) y su texto en inglés.
Probado en PPSSPP (-DEFFECT_TEST, Fina con Focus on surviving!, Thunderlist y Undine's Blessing): "Campo grupo 3T
Boost DEF" baja a 2T y 1T al terminar cada turno del grupo, sigue en la segunda oleada y desaparece; Thunderlist
pone "Campo enemigo 5T Reduce lightning resistance" y los dos campos se ven a la vez.

**Ruptura (break).** Los 68 monstruos con MonsterBreakID y datos en `break_status.json` del repo (casi todos del
Vortex; en Lapis, New Trial of the Dragon King) tienen barra de ruptura (amarilla, bajo su HP). Como
`BattleCalc::calcBreak`: en cada acción contra ellos, por cada tipo de arma que lleve la unidad, la barra baja
BreakAtk del arma (74dTs6k1, casi siempre 100) × 100 / RHe del monstruo para ese tipo (100 = débil, 2000 = casi
nada); sin arma no rompe. Al vaciarse: "BREAK!", el monstruo usa sus stats y resistencias rotas los turnos que
diga su registro; al acabar vuelve a la normalidad y la barra se rearma con su aumento tras la primera ruptura
(MonsterUnit::getMaxBp). DefineMst trae BLEAK_DAMAGE_CTRL = 1 y COEF = 0.8 (cada acción extra de la misma unidad
en el turno rompe 0.8× menos; en la PSP cada unidad actúa una vez por turno).

**Monstruos de varias partes.** Los 74 monstruos con varias filas en F_MONSTER_PARTS_MST (Architeuth, Dark
Maelstrom, Trefle, Antenolla, Air Force…) salen como en el original: cada parte es un enemigo con sus propios HP,
stats, IA, habilidades y acciones por turno; el sprite es uno solo y sigue en pantalla mientras viva alguna parte;
hay que derrotarlas todas. El objetivo automático prefiere el núcleo (CoreFlg), como `PlayerParty::getActiveTarget`.
Los nombres de las partes solo existen en japonés y se traducen (Tentacle, Vine, Root, Leaf, Flower, Laser
Cannon, Missile Pod…). La mira de cada parte se coloca ajustando sus TouchRect a la caja del sprite.

**Espers.** En el inicio, Espers muestra los 20 espers del juego con su ilustración, rango, nivel, stats y ataque;
✕ elige cuál va con el grupo. Se obtienen como en el original: cada misión activa interruptores al superarla
(F_MISSION_MST.dIPkNn61) y `820<EE><R>00` significa "esper EE en rango R". El rango 1 lo da su misión de historia
(Siren: Siren's Tower - Top Floor; Ifrit: Inferno Hollow - Fire Beast's Lair…) y llega fresco, a nivel 1. Ganan
la misma EXP que el grupo hasta el nivel máximo del rango; ahí se puede hacer su "Trial of…" (2★) y luego su
"New Trial of…" (3★), que lo despiertan y lo regresan a nivel 1. Las Trials salen con # y bloqueadas hasta
entonces. Bahamut no tiene misión de rango 1: Trial of the Dragon King lo da directo en 2★.
En batalla, la barra EVO se llena con cada acción del grupo; al 100 %
la primera fila de △ es "Invocar": aparece la ilustración y el ataque del esper (Lunatic Voice, Hellfire…), con daño
según sus stats y sus efectos (sueño, etc.).

**Objetos en batalla.** L abre los consumibles (Poción, Éter, Elixir, Cola de fénix, Antídoto…); los de un aliado
preguntan a quién.

**Grupo y niveles.** Grupo en el inicio abre el menú de grupo: a la izquierda los 6 huecos, a la derecha todas
las unidades con sprite (← → página, L/R saltan 300), con vista previa animada y estadísticas del nivel actual.
Cada unidad empieza en nivel 1 y sube con la EXP de los monstruos derrotados (la de cada monstruo del juego),
con la curva de crecimiento y la tabla de EXP de su rareza. Al terminar la misión se ve la EXP y quién subió.
Grupo, EXP y misiones superadas se guardan en `save.dat`.

Las unidades que no estén en `units/` (escala 0.75) se toman de las del visor (escala 0.5) y se dibujan a 1.5x:
en PPSSPP ponlas en `FFBEBATTLE/units_lo/` (basta mover la carpeta `FFBEPSP/units` ahí y renombrarla); en la PSP
también sirve dejarlas en la carpeta hermana `FFBEPSP/units/`.

```
cd psp/battle && make          (o con Docker como el visor)
```

Carpeta del juego:
```
FFBEBATTLE/EBOOT.PBP
FFBEBATTLE/battle.dat       estadísticas, habilidades y cuadros de golpe (tools/build_battle_data.py)
FFBEBATTLE/missions.dat     mundos, regiones, mazmorras, misiones y oleadas (tools/build_missions.py)
FFBEBATTLE/items.dat        equipo, consumibles, pueblos y tiendas, botín (tools/build_items.py)
FFBEBATTLE/ai.dat           guiones de IA de los monstruos (tools/build_ai.py)
FFBEBATTLE/espers.dat       espers: rangos, stats, ataque, misión que los da (tools/build_espers.py)
FFBEBATTLE/espers/          ilustraciones de los espers (espers.pak)
FFBEBATTLE/save.dat         misiones superadas, grupo y EXP de cada unidad (lo crea el juego)
FFBEBATTLE/units_lo/        unidades del visor a 0.5 (opcional, para elegir cualquiera)
FFBEBATTLE/party.txt        6 ids de unidad, uno por línea (opcional)
FFBEBATTLE/units/           unidades a escala 0.75 (.fbu o .pak)
FFBEBATTLE/monsters/        monstruos (.pak)
FFBEBATTLE/bgs/             fondos (.pak)
```

## Qué hace el combate
- **Estadísticas reales** de cada unidad (nivel máximo + potenciadores; todavía sin equipo) y de cada monstruo.
- **Habilidades, magias y LB reales**: lo que aprende cada unidad según los datos del juego, con su costo de MP,
  elemento, área (uno / todos / al azar), modificador y cuadros de golpe. △ abre la lista; el LB (□) usa el de la unidad.
- **Curaciones**: base + (SPR×0.5 + MAG×0.1) × modificador.
- **Daño**: físico ATK²/DEF, mágico MAG²/SPR, híbrido el promedio; × modificador × (1 − resistencia elemental
  promedio del enemigo); variación 85–100 %. Habilidades "que ignoran defensa" reducen DEF/SPR en su %.
- **Cadenas**: cada golpe a menos de 20 cuadros del anterior sobre el mismo enemigo suma +0.1 (máximo x4).
- **Efectos secundarios**: mejoras y bajas de ATK/DEF/MAG/SPR, resistencias elementales (Barfire, imperil),
  estados (veneno, ceguera, sueño, silencio, parálisis, confusión, enfermedad, petrificación, paro) con la
  resistencia de cada monstruo, curar estados, revivir, regeneración, MP, reducción de daño, disipar, quitar bajas,
  llenar LB, añadir elemento a los ataques y drenar HP. Las habilidades de un aliado preguntan a quién.
  Los estados se ven en el panel (A+ D- VEN SUE…) y encima de cada enemigo; duran sus turnos reales.
- **LB real**: el costo en cristales del LB de cada unidad; la barra se llena al atacar y al recibir golpes.
- **IA real de los enemigos** (F_AI_MST, `ai.dat`): cada monstruo sigue su guion del juego, con sus acciones por
  turno, condiciones (su HP, qué le pegó el turno anterior —ataque, magia, elemento, LB—, si sus compañeros
  siguen vivos, banderas y contadores para sus ciclos de 3-4 turnos, usos limitados, cada N turnos),
  probabilidades y a quién apunta (al azar, menos HP, más ATK…). Actúan uno tras otro. Ejemplo: Belmodar responde
  con Megavolt cuando le pegan con un ataque normal. Los monstruos sin guion atacan o usan una habilidad al azar.
- **Turnos**, victoria / derrota, KO, LB que se llena al golpear y al recibir golpes.
- Las habilidades cuyo efecto todavía no está programado (contraataques, invocaciones, cobertura…) aparecen en gris.

Controles (entre paréntesis, la tecla por defecto en PPSSPP):
↑↓ unidad / moverse en la lista · ←→ objetivo · ✕ ataque o usar (Z) · △ habilidades (S) · □ LB (A) ·
○ defender / cerrar lista (X) · L objetos (Q) · R cadena (W) · START terminar turno (Espacio) · SELECT huir al menú (V)

## Datos (battle.dat)
```
python tools\build_battle_data.py CARPETA_MST exvius-offline\source\server\content\battle battle.dat
```
- CARPETA_MST lleva los .ndjson que lista el script al inicio (static/mst_decoded y static/text_decoded de los zip).
- `F_MONSTER_MST.tsv` y `F_MONSTER_PARTS_MST.tsv` están en el repositorio de exvius-offline
  (`source/server/content/battle/`).
- battle.dat v3 guarda cada monstruo por su id de batalla (16,931), con su sprite; el juego los lee del disco
  al empezar cada oleada, así que solo unidades y habilidades ocupan memoria.

## Equipo y tiendas (items.dat)
```
python tools\build_items.py CARPETA_MST exvius-offline\source\server\content\battle items.dat
```
4,273 piezas de equipo, 130 consumibles, 80 pueblos con la misión que abre cada uno, 987 artículos en tiendas y
26 botines de equipo de monstruos (0.83 MB).

## IA (ai.dat)
```
python tools\build_ai.py CARPETA_MST - ai.dat
```
2,778 guiones con 48,454 reglas (4.7 MB). En la PSP solo el índice queda en memoria; las reglas de cada monstruo
se leen al empezar la oleada. El formato de las reglas está explicado al inicio de `build_ai.py`.

## Nombres reales de los campos (tools/token_names.py)
Los campos del juego están ofuscados (`0dQ4JPAp`…), pero `libgame.so` del APK conserva sus símbolos. El script
desensambla cada `<Tabla>Response::readParam` (compara el token con strcmp y guarda en el maestro) y lo empareja
con el setter que escribe en ese desplazamiento:
```
python tools/token_names.py lib/arm64-v8a/libgame.so MonsterPartsMst
```
Así se supo, por ejemplo, que `0dQ4JPAp` = CoreFlg, `7KYufEd5` = TouchRect, `m28pD1GM` = MultiDeadFlg.
Necesita `llvm-objdump` y `nm`.

## Guiones (scripts.dat)
```
python tools/build_scripts.py CARPETA_MST missions.dat scripts.dat
```
Lee F_TEXT_BATTLE_SCRIPT (trae el guion completo: id, condición, comandos y texto en inglés) y guarda solo los
guiones que usan las misiones: 3,226 guiones, 3,870 eventos, 36,991 comandos, 760 KB de texto (1.2 MB).
missions.dat (FMS2) guarda en cada oleada el límite de turnos y el id de su guion; en las peleas de escenario el
guion sale de ScenarioBattleMst en `source/server/responses.json` del repo.

## Pasivas (passives.dat)
```
python tools/build_passives.py CARPETA_MST exvius-offline/source/server/content/battle passives.dat
```
F_ABILITY_MST con CommandType (KosY4a18) 1; efectos en 2kq0BpnD/Ha9G5sCS separados por '@' (listas '&' como
máscara de bits). Quién las aprende: UnitSeriesLvAcquireMst (LowRare 2EusAP6T — 0 = rareza más baja de la serie —,
Level 7wV3QZ80, NvType 5Mgpv8hJ, NvExLv f8vk4JrD, UnlockType 59kRbpKz; se omiten despertar EX y desbloqueos).
Equipo: t42Xb3jV; materia: t42Xb3jV de F_MATERIA_MST; razas: Tribe a9qg8vnP de F_MONSTER_PARTS_MST. 11,283
pasivas, 3,388 unidades, 2,831 equipos, 1,461 materias, 16,931 monstruos (1.5 MB). En RAM solo queda la tabla de
pasivas (135 KB); lo demás se busca en el archivo.

## Efectos de campo (fields.dat)
```
python tools/build_fields.py CARPETA_MST fields.dat
```
F_FIELD_EFFECT_MST y F_TEXT_FIELD_EFFECT_EXPLAIN_SHORT (static/mst_decoded y static/text_decoded del zip
exvius-data-001): 494 campos de 216 B (107 KB, todo en RAM).

## Espers (espers.dat)
```
python tools\build_espers.py CARPETA_MST missions.dat Ver30_beast1_common.cpk salida
```
`Ver30_beast1_common.cpk` está en `native/common_lang/sd/beast/` de los datos. Sale `espers.dat` (14 KB) y
`espers.pak` (60 ilustraciones, 4 MB). Daño de invocación (como `BattleCalc::calcBeastMagic` /
`calcBeastAttack`): ver «Evocación (124) y daño de invocación del original».

## Misiones (missions.dat)
```
python tools\build_missions.py CARPETA_MST exvius-offline\source\server\content\battle missions.dat
```
Necesita además F_WORLD_MST, F_AREA_MST, F_DUNGEON_MST, F_MISSION_MST, F_BATTLE_BG_MST y los textos
F_TEXT_WORLD_NAME, F_TEXT_AREA_NAME, F_TEXT_DUNGEON_NAME, F_TEXT_MISSION. Resultado: 7 mundos (Lapis,
Paladia, Dimensional Expanse, Levonia 1 y 2, Story Event, Dimensional Vortex), 984 regiones, 2,678 mazmorras,
12,449 misiones con batallas y 28,657 oleadas (2.4 MB). Incluye las 338 misiones "de campo" (exploraciones y
escenas con pelea de guion, como Siren's Tower - Top Floor o las Trials de los espers): no tienen fases en
F_MISSION_PHASE_MST y sus grupos salen de `content/field_group_bindings.json` del repo. Como no hay mapa que
recorrer, se juegan 2 encuentros aleatorios de la zona y luego cada pelea del guion como jefe.

Para no copiar los 1.2 GB de monstruos, `mission_assets.py` arma paquetes solo con lo que usan ciertos mundos:
```
python tools\mission_assets.py missions.dat battle.dat salida_monstruos FFBEBATTLE\bgs salida --worlds 1
```
(Lapis: 394 monstruos y 158 fondos, unos 115 MB.) Si falta el sprite de un monstruo, la batalla igual se juega:
el enemigo sale como un recuadro con "?".

## Herramientas
```
python tools\convert_units.py DATOS salida_monstruos --kind monster --scale 0.75
python tools\pack_units.py salida_monstruos FFBEBATTLE\monsters --max-mb 23 --name monsters
python tools\convert_bgs.py DATOS FFBEBATTLE\bgs
python tools\convert_units.py DATOS salida_unidades --scale 0.75
```

**Últimos efectos de monstruo (140, 139, 141, 162; 24 nov 2026).** Con esto los monstruos ya no tienen ningún tipo
de efecto sin hacer.
- **140 quitar resistencia a estados**: por cada estado marcado, la resistencia del objetivo cuenta como 0 durante
  p10 turnos (`getTotalStatusResist` la pone a 0 después de sumar todo). Se ve "RS-" en el estado.
- **139 daño cada turno** (los "lamentos", "Kindling"...): al lanzar se guarda la ATK / DEF / MAG / SPR del lanzador;
  al final de cada turno del objetivo se calcula un ataque (físico o mágico) con esa estadística y el modificador p2,
  con elementos, + p3 fijo. Varios a la vez según su id (hasta 4 en la PSP). Se ve "DOT"; puede matar.
- **141 quitar efectos**: lista de ids del juego (subidas, bajadas, resistencias elementales, mitigación, provocar,
  elemento añadido, espejismo, berserk, lázaro) y cuántos (p2 > 0: al azar hasta ese número; si no, todos).
- **162 precisión**: física 100 + p1 − esquiva (una baja de −50 hace fallar la mitad de los golpes aunque no haya
  esquiva); mágica: falla con esquiva mágica − p2.
Probado en PPSSPP (Grandshelt Catacombs - Exploration, con -DEFFECT_TEST): Kindling pone "DOT" a los cuatro enemigos y
al final del turno les quita 865 / 1066 / 1042 (los tentáculos mueren por el daño continuo); con Chimeric Glare el
Architeuth falla un golpe a Lasswell; "Resistance to poison has been blown away" muestra "RES. 0" y "RS-".

**Octava tanda de efectos de unidades (24 nov 2026).** Las habilidades aprendidas sin efecto bajan de 68 a 33
(de 11,094).
- **113**: muerte instantánea o daño mágico (como 112 pero con MAG y SPR ignorada en p4 %).
- **118 cubrir a un aliado** (Royal Guard): el lanzador cubre solo al aliado elegido (reducción p1..p2, p3 %, p4 turnos).
- **84 Sealing Blade**: anula la siguiente magia sellable (SpFunction[0]) que lance cualquiera, aliado o enemigo; el
  que sella recupera p2 % del MP de esa magia; p3 veces, p1 turnos. Se ve "SEL" y "SELLO".
- **47 Libra / Analyze**: abre la ficha del monstruo (HP, MP, resistencias elementales y a estados); ✕ / ○ la cierra.
- **28 Salve**: abre la lista con los objetos de la habilidad que tengas; el objeto va a todos los aliados.
- **71**: hace lo de la habilidad p1 ("Magic Use" → Dystopia, "Lvl Up" → su mejora).
- **45 Dualcast**: después se pueden lanzar dos magias blancas, negras o verdes.
- **1005**: copia las mejoras del objetivo (estadísticas, resistencias, killers, elemento, espejismo, reflejo, lázaro…)
  al lanzador, a sus aliados o a todos.
- **Corrección importante**: las magias que se pueden reflejar ignoraban toda la SPR del objetivo (el bit de "se refleja"
  se sumaba al % de SPR ignorada). Ya no.
Probado en PPSSPP (Grandshelt Catacombs - Exploration, con -DEFFECT_TEST): Analyze abre la ficha del Architeuth (HP
3000/3000, Fuego −50, Rayo −50, Tierra +50, PET 100); Sealing Blade pone "SEL" y el Banish de Fina no hace daño;
Dualcast deja dos magias ("Multiple: 2 mas", solo Blizzard disponible) y se lanzan las dos; Yojimbo's Power (113) quita
gran parte del HP; Magic Use golpea a todos (365 a cada tentáculo); Royal Guard sobre Fina y el golpe va a Lasswell.
Salve dice "No tienes ninguno de esos objetos" sin pociones (la partida de prueba no tenía); Twist of Fate (1005) no se
pudo ver porque los enemigos no tenían mejoras.

**Novena tanda (24 nov 2026): ya no queda ninguna habilidad aprendida sin efecto (0 de 11,094).**
- **23**: daño mágico más fuerte contra una raza (como 22 pero mágico; Requiem, Hallowed Song).
- **32**: llena la barra de invocación (EVO) entre p1 y p2, tope 10, solo si tienes algún esper.
- **38 Pray**: con p5 % cura a todos; si falla sale el texto del juego ("Your prayers went unanswered").
- **44 / 52 (comando)**: lanzar dos (o tres) magias de una clase: negra, blanca, verde o azul.
- **48 Drink / 50 Throw**: abre la lista de objetos que se beben o se lanzan (Hero Drink, Grenade…); el objeto se usa
  normal y la habilidad gasta su MP.
- **57**: canto que da MP cada turno a todos (se ve "RG").
- **97**: habilita una habilidad unos turnos (Black Wings Serenade da Dual Black Magic a todos) o, si apunta a sí misma,
  lanzamiento múltiple.
- **76 Pilfer / Collect**: roba gil del monstruo (su gil robable, MonsterPartsMst ATM35pjf); se cobra al ganar.
- **82 Recall**: lanza una magia negra al azar según sus pesos.
- **11 Life Giver**: el lanzador cae y el aliado recupera p1 % de HP y p2 % de MP.
- **119 / 123**: contraataque con ataque normal al recibir un golpe físico (a sí mismo) o cuando golpean a otro aliado.
- **133**: pasa las bajas de ATK/DEF/MAG/SPR del aliado al lanzador.
- **131 Requiem of Ruin**: daño cada turno a todos mientras el lanzador canta.
- **132 Missile Tetrad**: al turno siguiente lanza otra habilidad.
- **148 / 144 y zombi**: el estado zombi existe en el juego (Zombie Virus de algunos monstruos): curar a un zombi le hace
  daño y revivirlo lo derriba; Holy Aid (148) lo cura.
- **163**: baja la resistencia del enemigo a un tipo de arma (más daño de quien lleva esas armas).
- **1006**: habilita una lista de habilidades unos turnos. **1020**: recarga usos de habilidades limitadas.
  **1024**: daño de evocación (sin barra de moral, sin el extra de la moral).
- **105 Inferno - Divine**: daño mágico con la MAG cambiada por el MP actual (con tope).
Probado en PPSSPP (Siren's Tower y Grandshelt Catacombs, con -DEFFECT_TEST): Pilfer "Robado: 3 gil"; Pray falla con
"Your prayers went unanswered"; Throw lanza la Grenade (5000 a cada mago); Drink usa el Hero Drink (A+D+M+S+); Dual Black
Magic deja dos magias y solo las negras quedan disponibles; Recall lanza una magia a todos (2577 y 586); Requiem of Ruin
pone "DOT" y el lanzador queda "CANTA"; Missile Tetrad lanza su ataque al empezar el turno siguiente; Black Wings
Serenade pone "RG" a todos y Fina recibe Dual Black Magic en su lista; Life Giver derriba a Lasswell (1738) y deja a
Lightning con todo el HP y MP; con la compilación que fuerza los contraataques, un golpe a Lasswell hace contraatacar a
los dos (Human Imitation y Antagonize). No se vieron en la prueba: Steal Weakening (no había bajas), Cripple Shot (pide
180 MP), Loud Yell (la barra EVO no se ve sin esper equipado) y el zombi.

## Mapas recorribles (25 nov 2026)
- `tools/mapbin.py`: lector de map.bin (formato sacado del cargador real de libgame.so); los 882 mapas del juego cuadran byte a byte.
- `tools/build_maps.py <mapa.cpk> <salida.fmp>`: convierte un mapa (hojas a la mitad con paleta, capas, colisión, objetos, eventos con su guion, textos en inglés de `map_text_sg.txt`).
- `psp/mapview` → EBOOT "FFBE PSP - Mapas" (carpeta `FFBEMAPS`, mapas en `FFBEMAPS/maps/`): recorrer el mapa con colisión, cambiar de submapa (L/R) o de mapa (SELECT/START), △ rejilla de colisión, ✕ hablar.
- Probado en PPSSPP: Mitra completa y diálogo de un NPC en inglés.
- 25 nov 2026: NPC con su sprite y animación (F_NPC_MST), jugador con el sprite de campo de Rain en 8 direcciones (`chara1.fmp`, `build_maps.build_chara`), y la máquina de guiones `psp/src/fieldvm.c` (mensajes con nombre y páginas, elegir, interruptores, variables, si, mover, mostrar/ocultar, fundidos y cambiar de submapa). En el visor: ✕ habla, □ va al siguiente NPC, ○ + □ enciende los interruptores de las páginas. Probado: el soldado de Mitra y la puerta de la tienda.
- 25 nov 2026: cofres (FieldTreasureMst del repo: "Obtained Bronze Knuckles x1" en Mitra) e imágenes y nombres comunes de `map_common` (cofres, personajes). `build_maps.py` necesita ahora además `/tmp/mapcommon` (contenido de Ver58_map_common.cpk y Ver94_map_common_tutorial.cpk).
- 25 nov 2026: **pueblos en el EBOOT principal**. `psp/src/field.c` (compartido). En la Tienda, △ visita el pueblo marcado (`FFBEBATTLE/maps/<recurso>.fmp` + `maps/towns.dat` + `maps/chara1.fmp`; 80 pueblos). Las tiendas del pueblo (comando 0x44) abren la lista de esa tienda y ○ regresa; los cofres dan objetos y gil de verdad; salir por la salida del pueblo o START vuelve al menú y guarda (save.dat FSV6 con interruptores y variables del campo). `build_maps.py` escribe ahora FMP2 (hojas altas en trozos); `build_items.py` guarda la tienda de cada objeto.
- 25 nov 2026: **exploraciones**. `tools/build_explorations.py plan|scan|maps` (mapa de la mazmorra + piso de la misión de F_MAP_EXT_RESOURCE_MST, encuentros de `event_encounters.json`, peleas de guion 0x47) → `FFBEBATTLE/maps/x<misión>.fmp`, y `build_missions.py ... missions.dat plan.json` (una oleada por grupo). En el menú de misiones, las que tienen mapa se recorren: paso a paso por baldosas, encuentros aleatorios según la baldosa, cofres, jefes de guion, y al salir por la entrada o la salida «Quest Clear» y recompensas. L + R + START abandona. Todos los mapas usan ahora la entrada de la cabecera de map.bin y el movimiento por baldosas del original; los textos se pasan a ASCII (comillas tipográficas).
- 25 nov 2026: hojas de más de 512 px de ancho (piezas de 512 px cada 256 px), velocidad del original (8 px por cuadro, 6 en diagonal), veneno al andar (−1 PV por paso) y pasiva 43 (menos encuentros).
- 25 nov 2026: **escenas de historia**. `python3 tools/build_scenes.py /tmp/mst <carpeta de .cpk> /tmp/scn` → `maps/s<id>.fmp` (220 escenas, ~800 MB) y `story.dat`; los personajes de escena con `build_maps.build_chara(map_character<id>.png)` → `maps/chara<id>.fmp`, y los globos con `build_maps.build_emote(emotion_icon.png)` → `maps/emote.fmp`. Copiar `story.dat` junto al EBOOT de `FFBEBATTLE` y los .fmp en `FFBEBATTLE/maps/`. Las escenas salen solas: al salir de los resultados de una misión, al entrar en una mazmorra, al entrar en un pueblo o al salir de él, si toca según los interruptores de la historia; X avanza los diálogos. En las escenas la vista se aleja para ver el mismo alto de mapa que el original.
- 25 nov 2026: **música**. `python3 tools/build_bgm.py /tmp/mst <repo>/source/server <carpeta de .cpk> SALIDA --world 1` baja los `.acb`, quita el cifrado de la HCA y escribe `SALIDA/bgm/<nombre>.fbm` (intro + bucle en MP3; hace falta ffmpeg con libmp3lame). `build_missions.py` escribe además `music.dat` y `bgids.dat` junto a missions.dat. Copiar la carpeta `bgm/`, `music.dat` y `bgids.dat` dentro de `FFBEBATTLE`. Suena la del menú, la de cada fase de batalla, la de cada mapa o pueblo, la que piden los guiones y la fanfarria al ganar.
- 25 nov 2026: **efectos de mapa (0x55, SpriteStudio)**. Sacar `native/common_lang/sd/mapEffect/*.cpk` (la Ver más alta de cada archivo) a una carpeta y `python3 tools/build_mapfx.py CARPETA_SSBP SALIDA/fx <carpetas con los .fmp ya hechos>`; copiar `SALIDA/fx` a `FFBEBATTLE/maps/fx` (y a `FFBEMAPS/maps/fx` para el visor, que ahora muestra cuántos efectos hay). Nubes, agua, niebla, luz, viñetas, cielos y vapor salen en pueblos, exploraciones y escenas.
- 25 nov 2026: **efectos de sonido de los mapas (0x10, 0x69, 0x6a)**. Bajar `native/common_lang/sound/se/android/Ver36_SE.acb` y `Ver15_System.acb`, `python3 tools/scan_se.py CARPETA_DE_CPK usados.json` (cues que usan los guiones) y `python3 tools/build_se.py SE.acb System.acb usados.json SALIDA`; copiar `SALIDA/se` a `FFBEBATTLE/maps/se` (y a `FFBEMAPS/maps/se`; el visor muestra el último sonido).
- 25 nov 2026: **sonidos de batalla**. Bajar `static/mst_decoded/F_EFFECT_GROUP_MST.ndjson`; `python3 tools/build_battle_se.py /tmp/mst <repo>/source/server/content/battle F_EFFECT_GROUP_MST.ndjson SALIDA` (escribe `battlese.dat` y `battle_se_used.json`) y luego `build_se.py SE.acb System.acb usados.json SALIDA/battle_se_used.json SALIDA`. Copiar `battlese.dat` a `FFBEBATTLE` y `se/` a `FFBEBATTLE/maps/se`.
- 25 nov 2026: **música de todos los mundos**: `build_bgm.py ... --world ''` (441 pistas, 574 MB) → `FFBEBATTLE/bgm`. Sonidos de sistema en batalla (cristales, oleada, jefe, derrota).
- 25 nov 2026: **sonidos de menú** (✕ = System 0, ○ = 1, cruceta = 2, como `LapisSoundPlayer::playOk/playCancel/playCursor`): `echo '{"105": {"0":1,"1":1,"2":1,"3":1,"69":1}}' > menu.json` y `build_se.py SE.acb System.acb menu.json SALIDA`; copiar `SALIDA/se/*` a `FFBEBATTLE/maps/se`.
- 25 nov 2026: **efectos BISHAMON (en estudio)**: `python3 tools/bmb.py efecto.bmb` muestra texturas y árbol de nodos; `python3 tools/bmb.py --scan CARPETA` cuenta los tipos de nodo. Los `.bmb` están en `native/common_lang/sd/battleEffect/` y `effectResource/`. Aún no se dibujan.
- 25 nov 2026: **efectos BISHAMON con el motor original**: `tools/bishamon/` ejecuta el código de `libgame.so` (del APK del repo) en Unicorn (`pip install unicorn`; numpy y Pillow para `preview.py`). Necesita `bishamon/bmshaderpack.bin` de `static/client/game-assets.apk` y los `.bmb`/`.png`/`.m3r` extraídos de `native/common_lang/sd/battleEffect` y `effectResource` (las rutas están arriba de `bake.py`). `bake.setup()` y `bake.bake('atk_stab1_white')` devuelven, por cuadro, los triángulos que dibuja el juego. Aún no se convierten para la PSP.
- 26 nov 2026: **efectos visuales de batalla (BISHAMON)**. Bajar `static/mst_decoded/F_EFFECT_MST.ndjson`. `python3 tools/build_battle_fx.py /tmp/mst <repo>/source/server/content/battle F_EFFECT_GROUP_MST.ndjson F_EFFECT_MST.ndjson SALIDA` escribe `battlefx.dat` y `fx_variants.json`; `python3 tools/bishamon/prio.py SALIDA/battlefx.dat SALIDA/fx_variants.json SALIDA/fx_prio.json <ids de tus unidades>` las ordena; `python3 tools/bishamon/bake_batch.py SALIDA/fx_prio.json FX [desde] [cuántas]` hornea con el motor original (se salta lo hecho; deja `FX/_tex.json`); `python3 tools/build_fx_textures.py <png de los efectos> FX/tex FX/_tex.json` hace las texturas. Copiar `battlefx.dat` a `FFBEBATTLE` y `FX/*.fbe` + `FX/tex` a `FFBEBATTLE/fx`. Lo que no esté horneado no se ve (sin error). `tools/bishamon/fbe_view.py archivo.fbe cuadro x y salida.png` dibuja un cuadro como la PSP.
- 26 nov 2026: **golpes críticos** (10 % + pasivas «Critical +N%», máx. 70 %, × 1.5 y sonido 69; solo ataque normal) y **efectos de los guiones** (comando 5). Rehacer `scripts.dat` con `build_scripts.py` y `battlefx.dat` (ahora FBF2, el EBOOT nuevo no lee el viejo) con `build_battle_fx.py`. `tools/bishamon/prio.py` acepta `--missions missions.dat --worlds 1 --repo <repo>/source/server/content/battle` para poner primero las habilidades de los monstruos de esos mundos.
- 26 nov 2026: **pasiva 52** (comandos de lanzamiento múltiple en el menú) y **sacudidas de pantalla** de los efectos (ShakeFrame; `battlefx.dat` rehecho). `tools/bishamon/run_bake.sh lista.json SALIDA` hornea y reinicia si un efecto se cuelga; `tools/bishamon/ship.py SALIDA.tar [archivos]` empaca lo horneado que aún no se mandó (`FFBEBATTLE/fx/…`) y borra los `.fbe` ya empacados.
- 26 nov 2026: **todos los efectos horneados** (8,761 de 8,762). `bake_batch.py` reinicia el proceso cuando el emulador se queda sin montón; `fbe.py` parte las tandas de más de 65,535 vértices; el EBOOT no carga los `.fbe` de más de 14 MB (27 efectos demasiado pesados para la PSP) y `ship.py` ya no los empaca.
- 26 nov 2026: **comandos de guion 12 (música), 16 (sonido), 19 (música de victoria), 25 (fondo) y 27 (posición de los estados del monstruo)**. Rehacer `scripts.dat` con `build_scripts.py` (el EBOOT nuevo lee los nombres de música del bloque de texto). Para tener todos los mundos: empacar todos los `.fbu` de monstruos (`pack_units.write_pack`, ≤ 24 MB por paquete) en `FFBEBATTLE/monsters` y todos los `bgs_NN.pak` de `convert_bgs.py` en `FFBEBATTLE/bgs`.
- 26 nov 2026: **rótulos de batalla del original** (CRITICAL!, WEAKNESS, PHYSICAL / MAGIC RESIST, RESIST y MISS de `battle_animation.ssbp`, como `BattleUnit::setDamage`). Sacar `spritestudio/battle/battle_animation.ssbp` y sus 4 `.png` de `native/en/sd/resources/Ver162_resources_tutorial.cpk` a una carpeta y `python3 tools/build_battle_uifx.py CARPETA SALIDA`; copiar los 12 archivos a `FFBEBATTLE/maps/fx`. Sin ellos, el fallo vuelve a salir como texto "MISS". También: `battlefx.dat` y `battlese.dat` rehechos con `battle.dat` como último argumento (`build_battle_fx.py … SALIDA battle.dat`, `build_battle_se.py … SALIDA battle.dat`) para que las partes 2+ de los monstruos de varias partes tengan sus efectos y sonidos.
- 26 nov 2026: **rótulos grandes de la batalla**: BOSS BATTLE (oleada de jefe; los mandos esperan a que termine), BREAK (ruptura), QUEST CLEARED (misión superada; los resultados salen al terminar), WIN (peleas del mapa) y GAME OVER (pantalla oscurecida; la música se para). Rehacer `maps/fx` con `build_battle_uifx.py` (ahora 22 archivos) y copiar los nuevos `battle_animation__battle_{boss,break,win,congrats,gameover}.*` a `FFBEBATTLE/maps/fx`.
- 26 nov 2026: **números de daño y cadenas con las fuentes del juego**. `python3 tools/build_fonts.py <repo>/static/client/…/common.cpk SALIDA` (la carpeta `font/` de `common.cpk`) y copiar `SALIDA/*.fnb` y `*.fmp` a `FFBEBATTLE/fonts`; rehacer `maps/fx` con `build_battle_uifx.py` (ahora también `battle_effect_chain`). Los números salen en azul (físico), morado (mágico), mixto o blanco, verde las curas, más grandes con debilidad y más chicos si resiste, con el salto del original; la cadena muestra «CHAIN!» y la cuenta en cifras doradas. Sin las fuentes vuelven los números de texto.
- 26 nov 2026: **cadena elemental y Defender**. La cadena suma +10 % por golpe y +20 % por cada elemento en común con el golpe anterior (tope 300 %), y si hubo elementos sale `battle_effect_elechain` bajo las cifras. **○ = Defender** (en el original, deslizar hacia abajo): la unidad recibe la mitad del daño hasta el inicio de su siguiente turno, sale el escudo del juego (grupo 9000170, `battle_unit_defense`) con su sonido, el rótulo GUARD al recibir golpes y, con la pasiva 28, recupera MP; los monstruos cuyo guion de IA dice «defender» ahora también lo hacen. La ayuda ya no se oculta con ○. Rehacer `battlefx.dat` con `build_battle_fx.py` (añade el grupo 9000170 a la 4.ª tabla) y `build_battle_uifx.py` (añade `battle_effect_guard`); copiar `battlefx.dat` a `FFBEBATTLE` y los 4 archivos `battle_animation__battle_effect_elechain/guard.*` a `FFBEBATTLE/maps/fx`.
- 26 nov 2026: **cadenas como el original y medidor «Chain Damage + N %»**. Los golpes seguidos del **mismo** atacante ya no encadenan (en el original lo rompen); dos golpes en el mismo cuadro dan **chispa** (+30 %, «SPARK CHAIN!») y cada golpe encadenado suena (System 66 normal, 67 elemental, 68 chispa). El medidor sale arriba a la derecha del campo con su barra azul / amarilla / roja, su número y sus luces. Para tenerlo: `python3 tools/build_battle_uifx.py CARPETA SALIDA` con `image/battle/battle.plist` y `battle.png` del mismo `Ver162_resources_tutorial.cpk` en CARPETA (escribe también `SALIDA/fonts/battle_chain_damage_mag_ui.*`), copiar `battle_animation__battle_effect_spchain.*` y `battle_animation__battle_chain_damage_mag_*` a `FFBEBATTLE/maps/fx` y `fonts/battle_chain_damage_mag_ui.*` a `FFBEBATTLE/fonts`; los sonidos con `echo '{"105": {"66":1,"67":1,"68":1}}' > c.json` y `build_se.py SE.acb System.acb c.json SALIDA`, copiar `SALIDA/se/s66..68.fse` a `FFBEBATTLE/maps/se`. Compilación de prueba: `make EXTRA_CFLAGS=-DTEST_CHAIN` (monstruos con 100 000 veces su HP, ataques normales de fuego y R hace atacar a todos a la vez).
- 26 nov 2026: **pantalla de avance entre oleadas** («Battle 1/3» con la barra BOSS ← START, Rain caminando y el nombre de la misión, como `WaveBattleScene::animationWaveBattle`) al empezar cada oleada de una misión (no en las peleas del mapa); los monstruos de la oleada salen al terminar, con el rótulo de jefe y el guion después. Y **OVERKILL**: los golpes que quedan de una acción siguen dando al objetivo que derribó y el primero muestra el rótulo. Hace falta `image/battle_wave/battle_wave.plist` + `.png` (de `Ver162_resources_tutorial.cpk`) junto a `battle_animation.ssbp` al correr `build_battle_uifx.py` (escribe `fonts/battle_wave_ui.*`), y `build_fonts.py` saca ahora también `battle_num34` / `battle_num48`; copiar a `FFBEBATTLE/fonts` y `battle_animation__battle_progress_line.*`, `__battle_num_bg.*` y `__battle_effect_overkill.*` a `FFBEBATTLE/maps/fx`. El letrero de texto con el nombre de la misión solo sale si faltan esos archivos.
- 26 nov 2026: **comando 24 de los guiones** (mover un monstruo: a un punto o relativo, en N cuadros; p. ej. sacarlo del campo). Rehacer `scripts.dat` con `build_scripts.py`.
- 26 nov 2026: **eventos de historia y misiones secundarias en los pueblos** (`F_MAP_EXT_RESOURCE_MST`): `python3 tools/build_town_events.py CARPETA_MST CARPETA_NPC SALIDA` rehace los pueblos con los 307 paquetes de eventos (salen o no según los interruptores, como en el original) y `build_mapfx.py` saca los 6 efectos nuevos (`ev_continued`, `ev_fewmonths`, `ev_nextseason`); copiar los `.fmp` a `FFBEBATTLE/maps` y los efectos a `maps/fx`. Para probar: `make EXTRA_CFLAGS=-DTEST_FIELD` (R / L cambian de submapa).
- 26 nov 2026: **misiones, mazmorras y pueblos se abren como en el original** (interruptores de `GateUtil`). `python3 tools/build_gates.py CARPETA_MST gates.dat` (necesita también `F_LAND_MST.ndjson`) y `python3 tools/build_scenes.py --dat CARPETA_MST story.dat_viejo story.dat` (todas las filas de escenas; las que no tienen paquete solo ponen su interruptor); copiar `gates.dat` y `story.dat` a `FFBEBATTLE`. El Airship - Deck ya no sale en la lista (es el tutorial) y los pueblos se abren por su interruptor.
- 26 nov 2026: **misiones secundarias de los pueblos** (aceptar, cumplir y cobrar, como el original). `python3 tools/build_quests.py CARPETA_MST quests.dat` (F_QUEST_MST, F_QUEST_SUB_MST y F_TEXT_QUEST) y copiar `quests.dat` a `FFBEBATTLE`. La partida pasa a FSV7 (lee las anteriores).
- 26 nov 2026: **rótulo con el nombre del pueblo al entrar** (comando 0x6e). Sacar `spritestudio/map_townname/*` de `native/en/sd/resources/Ver202_resources.cpk` y los `townname_*.png` de `native/en/sd/town/Ver97_town1.cpk` a una carpeta y `python3 tools/build_townname.py CARPETA FFBEBATTLE/maps/fx`. Compilación de prueba con todos los pueblos abiertos: `make EXTRA_CFLAGS=-DTEST_TOWNS`.
- 26 nov 2026: **partida nueva empieza por el tutorial** (Airship - Deck, misión 1110100, como el original) y **Informe de misiones** en el inicio (las secundarias aceptadas: en curso arriba, hechas abajo; el paso en curso con su objetivo, su contador y su texto). `build_quests.py` ahora escribe `quests.dat` FQS2 (con los textos `F_TEXT_QUEST_SUB_STORY` / `F_TEXT_QUEST_SUB_DETAIL`); hay que volver a copiarlo a `FFBEBATTLE`.
- 26 nov 2026: **Vórtice como en exvius-offline**: solo las campañas del archivo de eventos del repo, una casilla por campaña (con las mazmorras de todas sus áreas) y por temporada (L / R en la lista de regiones: Todos, Permanentes, Temporada 1-4, Colaboraciones, Otros; por defecto Temporada 1); las misiones con horario sin fila del servidor no salen. `python3 tools/build_gates.py CARPETA_MST gates.dat RUTA/event_archive.json RUTA/responses.json` (**gates.dat FGT3**, los dos .json en `source/server/` del repo). La partida pasa a **FSV8** (guarda la temporada; lee las anteriores).
- 26 nov 2026: **grupo inicial del original y huecos vacíos**: una partida nueva empieza con Lasswell y Rain (con el equipo inicial del repo: Broadsword, Bronze Helm, Leather Plate, Iron Gloves) y 4 huecos vacíos; en Grupo, □ quita una unidad (queda al menos una). **Guiones**: los mensajes sin nombre del tutorial («0, ,"…"») ya salen bien y las filas sin texto salen vacías; el comando 10 enciende su interruptor. Rehacer `scripts.dat` con `build_scripts.py`.
- 26 nov 2026: **Fabricar (recetas)**: nuevo punto «Fabricar» en el inicio (L / R: objetos, equipo, materia); las recetas se consiguen en tiendas (las de tipo 60, «Receta: …»), cofres y misiones secundarias; fabricar cobra los materiales y el gil y da el resultado (y el subproducto con su %), como `craft_exe` del repo. `python3 tools/build_recipes.py CARPETA_MST recipes.dat` (F_RECIPE_MST, F_RECIPE_BOOK_MST, F_TEXT_RECIPE_BOOK_NAME) y rehacer `items.dat` (`build_items.py` ahora mete los materiales de las recetas y los libros de las tiendas); copiar los dos a `FFBEBATTLE`. La partida pasa a **FSV9** (recetas que tienes; lee las anteriores).
- 26 nov 2026: **comando 31 de los guiones** (apoyo si alguien del grupo es cierta unidad o lleva cierta materia / equipo: texto, % del HP máx. de daño al monstruo y su efecto) y **pasivas de cadena y de repetir el ataque** (84 / 85 más % de cadena, 98 más tope, 44 repite el ataque normal; con doble empuñadura se duplica). Rehacer `scripts.dat` y `battlefx.dat` (`build_battle_fx.py` añade los grupos del comando 31) y hornear `eff_omega_000` y `eff_rabbit_newyear_2023` (`tools/bishamon/bake_batch.py`) con su textura `tex_newyear_rabbit01`.
- 26 nov 2026: **Tag-Team Attack (tipo 165) y pasiva 101**: las habilidades con 165 dejan que su mismo lanzador siga la cadena (y suman cuenta), y la pasiva 101 lo mismo con magia de ciertos tipos. Rehacer `battle.dat` con `build_battle_data.py` (efecto nuevo EF_TAGTEAM).
- 26 nov 2026: **+320 misiones de evento con las fases de otra** (`event_battles.json` del repo, como `battle_content.EventSource`): las misiones sin fases propias que el servidor arma con las peleas de otra misión ya salen en el Vórtice. Rehacer `missions.dat` / `music.dat` con `build_missions.py` y `scripts.dat` con `build_scripts.py`.
- 26 nov 2026: **+704 misiones reconstruidas** (`event_encounters.json` del repo, como `battle_content.event_encounter`): las que traen su propio paquete de batalla (fases, formaciones, monstruos, partes, habilidades, ruptura) y cuyos monstruos tienen sprite en `FFBEBATTLE/monsters`. Los monstruos y habilidades que chocan con los del repo reciben ids nuevos (`tools/encounters.py`). Rehacer **los cuatro con la misma opción**: `build_battle_data.py ... battle.dat --encuentros FFBEBATTLE/monsters`, `build_missions.py ... missions.dat plan.json --encuentros FFBEBATTLE/monsters`, `build_battle_fx.py ... SALIDA battle.dat --encuentros FFBEBATTLE/monsters` y `build_battle_se.py ... SALIDA battle.dat --encuentros FFBEBATTLE/monsters`. Hace falta `F_MONSTER_SKILL_SET_MST.ndjson` del juego en CARPETA_MST. Los jefes de más de 4 294 967 295 HP quedan en ese tope (el HP es de 32 bits en la PSP).
- 26 nov 2026: **monstruos con sprite de unidad y en espejo**: las partes con UnitID (MonsterPartsMst 3HriTp6B: Morgana, Itachi, Starlight Elena, Lasswell…) se dibujan con la animación de esa unidad (`units_lo`) y las que tienen FlipFlg (kSL0M69n) en espejo; con eso entran 19 misiones reconstruidas más (723). **Efecto 83** («Change current HP to …», Convert / Soul Spiral / Inherit Will). **Volumen de los sonidos** (comando 87 de los .acb) y el ambiente de fuegos artificiales (cue 110 de System.acb, BlockSequence). Rehacer `battle.dat`, `missions.dat` / `music.dat`, `battlefx.dat` y `battlese.dat` con `--encuentros`, y copiar a `FFBEBATTLE\maps\se` el `vol.dat` de `python3 tools/build_se_vol.py SE.acb System.acb SALIDA` y el `s110.fse`.
- 26 nov 2026: **modos especiales del Vórtice (1.ª parte)**: `python3 tools/build_modes.py CARPETA_MST modes.dat RUTA/event_archive.json` (necesita `F_SEASON_EVENT_REWARD_MST.ndjson` en CARPETA_MST) → copiar `modes.dat` a `FFBEBATTLE`. **World of Visions** (Footsteps of the High Summoner, To Liberate God, Celestial Machinery…): una expedición por mazmorra, sus misiones en orden y el grupo sigue como quedó (HP, MP, LB, veneno, petrificación y usos de las habilidades limitadas); perder o huir la abandona; □ en la lista de misiones la abandona a mano. **Dark Visions**: puntos al ganar (base + daño, daño recibido, caídos, turnos y cadena, con su rango SSS…C), mejor por misión, total del área y premios por puntos. **Torre** (Eltira's Spirit Temple): piso a piso. La partida pasa a **FSV10** («FSV:»; lee las anteriores).
- 27 nov 2026: **modos especiales del Vórtice (2.ª parte)**: expedición genérica para RM y supervivencia (`RunState`, bloque 'RUN2' en save.dat; la de supervivencia guarda todo el estado del grupo, récord y total de oleadas). Las Boss Rush Survival siguen siendo misiones normales, como en el cliente y en el repo (gQR24kST 0); Road to Glory no sale (sin fila del servidor). Probado el traspaso de HP y LB entre Amphysvena y Opiomorph y el abandono al huir. Bandera de prueba nueva: `-DTEST_RUNVIS`.
- 27 nov 2026: **TouchRect y comando 28**: los efectos, los números y la mira de los monstruos van en su TouchRect (`setTargetTouchRect`: caja de la animación × 1.8 centrada en su sitio), y las partes de los monstruos de varias partes en el suyo; battle.dat lleva al final el TouchRect de cada registro; el comando 28 de los guiones lo cambia.
- 27 nov 2026: **barra de moral** (`MoraleBarManager`): `python3 tools/build_morale.py CARPETA_MST morale.dat`; reglas de antes y durante la pelea, bonos de ATK/DEF/MAG/SPR según la moral, 1015 / 1016 / 1024 y las habilidades de moral (filas «Moral …» del menú △). Sale en TFA Morgana Tier 1..5. Bandera de prueba: `-DTEST_MORALE`.
- 27 nov 2026: **videos de invocación**: `python3 tools/build_summon_movies.py CARPETA_MST CARPETA_USM FFBEBATTLE/espers/movies` (60 videos .fmv, 166 MB; los .usm salen de los paquetes beastMovie del repo); al invocar se ve el video del ataque del esper (✕ lo salta) y luego el blanco de 1 s. **Opciones** en el inicio: «Girado» (pantalla completa, se gira la PSP) o «Vertical» (de pie en el centro). save.dat pasa a FSV11. Bandera de prueba: `-DTEST_EVO`.
- 27 nov 2026: **Fabricar en cantidad** (← / → y △ = máximo, como el deslizador de `CraftRecipeConfirmScene`; `python3 tools/build_recipes.py CARPETA_MST recipes.dat`); **tipo 7 de los Synth = Sequence** (`build_se.py` + `build_se_vol.py`: 11 sonidos rehechos); **grupo aparte** de Dark Visions / World of Visions y de Clash of Wills (SELECT en la lista de misiones; save.dat bloque SPT1). Banderas de prueba: `-DTEST_PARTY`.
- 27 nov 2026: **desafíos de las misiones** (`python3 tools/build_challenges.py CARPETA_MST CARPETA_BATALLA_DEL_REPO challenges.dat`, con F_CHALLENGE_MST y F_TEXT_CHALLENGE_NAME): △ en la lista de misiones los enseña; al superar la misión, pantalla de desafíos y sus premios (objetos, equipo, materia, recetas, gil). save.dat bloque CHL1.
- 27 nov 2026: **desafíos con las reglas del repo** (`exvius_challenges.py`), **categorías de unidad** (UnitMst GPUkhv72), contrarreloj, **lapis** (de desafíos, cofres y premios; save.dat LAP1) y **continuar** por 100 lapis (□ en la derrota, si la misión lo permite). `challenges.dat` FCH2. Bandera de prueba: `-DTEST_LAPIS`.
- 27 nov 2026: **equipo propio de los grupos aparte** (SELECT en su grupo; save.dat SPL1) y **Retos** («Rookie Quests» y «Advanced Quests» de F_SP_CHALLENGE_MST con las reglas del repo; `spchal.dat` con `tools/build_spchal.py`; save.dat SPC1).
- 27 nov 2026: **panel de retos** («Rookie Panel Quest», 3 × 3; spchal.dat FSP2) y **mapa de World of Visions** (fondo, iconos, camino, círculo mágico y Amelia; `tools/build_rmmap.py` → maps/rm). Bandera de prueba: `-DTEST_RMMAP=<mazmorra>`.
- 27 nov 2026: **interfaz con los gráficos del juego, 1.ª parte**: fuente del juego (FOT-SkipStd-E → `ui/font.uif`, `tools/build_uifont.py`), piezas de la interfaz (`tools/build_ui.py` → `ui/ui.fmp`), ventanas y filas del juego en todos los menús, inicio con la cabecera y los botones originales, y en batalla las ventanas de las unidades y los medidores del juego.
- 27 nov 2026: **interfaz con los gráficos del juego, 2.ª parte**: iconos de habilidades, objetos, materiales, equipo y materia (`python3 tools/build_icons.py CARPETA_MST CARPETA_CPK_ITEM FFBEBATTLE/ui` → `ui/icons/` + `ui/icons.dat`), menús de habilidades y objetos de la batalla en celdas del juego, ventana de diálogo y pantalla de resultados como el original; fuente a 9 px para que no se pisen las líneas.
- 27 nov 2026: **elegir misión como el original**: mapas del mundo, de cada tierra y de cada región con sus mazmorras, pueblos y caminos (`python3 tools/build_areamap.py CARPETA_MST CARPETA_IMAGENES FFBEBATTLE/maps/area`), placas de las misiones con su estado, desafíos y oleadas, y los estandartes del Vórtice (`python3 tools/build_gatebanners.py CARPETA_MST CARPETA_IMAGENES FFBEBATTLE/maps/gate`). En el mapa: cruceta = lo más cercano en esa dirección, L / R = por orden, ✕ entra (en un pueblo, lo recorre).
- 27 nov 2026: **iconos de las unidades** (`python3 tools/build_unit_icons.py CARPETA_CPK_UNIDADES FFBEBATTLE/ui`): en los paneles de batalla, el inicio, Grupo, Equipo, los resultados y la lista de unidades, que ahora es una rejilla de iconos.
- 27 nov 2026: **Equipo, Espers, Fabricar y Tienda como el original**: celdas del equipo con su hueco, icono, tipo y estadísticas; rejilla de espers con su miniatura (`python3 tools/build_esper_thumbs.py CARPETA_MST FFBEBATTLE/espers beast1_common.cpk beast1_common_tutorial.cpk`); fichas de receta con sus materiales; artículos de la tienda con su botón de comprar.
- 27 nov 2026: **el juego en inglés**: toda la interfaz de la PSP pasa al inglés, como el cliente Global (la traducción se verá después).
- 27 nov 2026: **ficha de Libra como el original**: nombre, razas, Lv, HP y MP sobre `libra_statusbg` y las 8 resistencias a elementos y a estados en sus marcos con iconos. `tools/build_ui.py` necesita además `native/en/sd/resources/Ver202_resources.cpk` en la carpeta de los cpk (de ahí sale `image/ui/libra/`). Compilación de prueba: `make EXTRA_CFLAGS=-DTEST_LIBRA` (SELECT abre la ficha del objetivo).
- 27 nov 2026: **ficha de la unidad como el original**: en Units, la página de UnitDetailScene (cabecera con estrellas y nombre, la unidad sobre su pedestal, Lv / EXP / estadísticas, niveles de magia, tipos de equipo y las pestañas Fixed / Magic / Special con resistencias, LB, magias y habilidades). ← / → cambian de unidad, L / R de pestaña, ↑ / ↓ desplazan y ✕ abre el equipo. Hay que rehacer `ui/` con `tools/build_ui.py` (269 piezas).
- 27 nov 2026: **barra de ayuda de la batalla con los iconos del juego** y **marca «NEXT» en los mapas de la historia** (el siguiente paso de la historia): `python3 tools/build_storysub.py CARPETA_MST FFBEBATTLE/maps/area` y `python3 tools/build_quest_anim.py CARPETA_SSBP FFBEBATTLE/maps/fx` (`spritestudio/quest_animation/` de `Ver162_resources_tutorial.cpk`).
- 27 nov 2026: **nubes sobre las tierras y regiones cerradas** en los mapas de la historia: `python3 tools/build_areaanims.py CARPETA_MST CARPETA_SSBP FFBEBATTLE/maps` (los `.ssbp` / `.png` de `native/common_lang/sd/world/Ver39_world1_common.cpk` y `native/common_lang/sd/land/Ver34_land1_common.cpk`).
- 27 nov 2026: **Informe de misiones y Opciones como el original**: el Informe con las fichas y la ventana de detalle del juego (objetivo, progreso y premios; `quests.dat` se rehace con `tools/build_quests.py` para llevar el tipo de misión), y Opciones con «Summon Animation» (ON / OFF), el video girado / de pie y el volumen de la música y de los efectos (se guardan en save.dat). Hay que rehacer `ui/` (307 piezas). Prueba: `make EXTRA_CFLAGS=-DTEST_QR` (acepta 4 misiones secundarias).
- 27 nov 2026: **Quests (retos) como el original**: la lista con la cabecera del grupo y las placas del juego (progreso, premio, botón de cobrar y «CLEAR» encima de los cobrados). Hay que rehacer `ui/` (313 piezas).
- 27 nov 2026: **Espers y Party como el original**: la ficha del esper con el tablero, su nivel, estrellas, estadísticas y el ataque; el grupo con cada unidad de pie en su pedestal y el marco de estadísticas. Hay que rehacer `ui/` (323 piezas).
- 27 nov 2026: **Desafíos y Rookie Panel Quest como el original**: los desafíos de la misión (△ en la lista de misiones) y los de tras la pelea con las placas del juego (estrella, premio, «CLEARED» / «Complete» / «In Progress» y «COMPLETE» si están todos), y el panel 3 × 3 con sus casillas rojas, «Claimed!» en las cobradas y «Panel Complete!». Hay que rehacer `ui/` (344 piezas).
- 27 nov 2026: **Rookie Panel Quest completo**: las dos páginas del tablero (la 2.ª cerrada hasta cobrar entera la 1.ª), la tira de premios extra («Board Completed!» y «Lines Completed: 1..8»), el moogle con su globo, la descripción del horario y las ventanas de detalle con △. Hay que rehacer `ui/` (354 piezas), `spchal.dat` (FSP3) e `items.dat`. Prueba: `make EXTRA_CFLAGS=-DTEST_PANEL`.
- 27 nov 2026: **Panel: las casillas que la PSP no puede hacer ya no bloquean** (Forzado por la PSP, decidido por el usuario): cuentan como hechas para las líneas, el tablero y la página 2, sin dar su premio («Not on PSP»). Solo cambia el EBOOT.
- 27 nov 2026: **Nubes que se van y ventana de Game Over como el original**: al abrirse una tierra o región sus nubes se van hacia la izquierda desvaneciéndose y su placa aparece (se guarda el EffectSwitchInfo); tras el Game Over, la ventana «Continue?» con Yes / No y la de rendirse. Hay que rehacer `maps/area/anims.dat` (FAN2) y `ui/` (359 piezas). Pruebas: `-DTEST_REVEAL`, `-DTEST_UI -DTEST_LAPIS`.
- 27 nov 2026: **Rango del jugador**: cada misión da su EXP de rango (F_MISSION_MST) y cada rango 100 lapis, como el original; se ve en los resultados y en la cabecera del inicio. `python3 tools/build_rank.py CARPETA_MST FFBEBATTLE/rank.dat` (necesita `F_TEAM_LV_MST.ndjson` de `static/mst_decoded/`). Las partidas de antes reciben el rango de sus misiones superadas al cargar. Hay que rehacer `ui/` (360 piezas).
- 27 nov 2026: **Premio diario por entrar**: al entrar al inicio en un día nuevo (reloj de la PSP) sale la ventana «Daily Rewards» con el calendario de 28 días y el premio de hoy, como el original; el mes es 2021-Jun, el que sirve el repo (1,900 lapis en el mes). `python3 tools/build_login.py login_calendar.json FFBEBATTLE/login.dat` (de `source/server/` del repo). Hay que rehacer `ui/` (383 piezas). Prueba: `-DTEST_LOGIN`.
- 27 nov 2026: **Invocaciones y unidades propias**: ahora solo se usan las unidades que tienes (partida nueva: Lasswell y Rain, y Dark Fina en la invocación del tutorial; las partidas de antes conservan las del grupo y las que ya tenían EXP) y se consiguen en **Summon** (nuevo botón del inicio) con lapis o tickets, en los estandartes que sirve el repo (Permanent, Season 1..4, Collab con L / R). Las unidades y los objetos clave de los premios (desafíos, retos, panel, premio diario…) ya se dan. `python3 tools/build_gacha.py REPO MST TEXT FFBEBATTLE/` → `gacha.dat`, `gachapool.dat`, `keyitems.dat`; hay que rehacer `ui/` (385 piezas) y `ui/icons` (`build_icons.py`, ahora con los objetos clave). Prueba: `-DTEST_GACHA`.
- 27 nov 2026: **Mejorar unidades** (nuevo botón **Enhance** del inicio, 4 pestañas con L / R): fusionar (EXP de los materiales como el original), despertar a la rareza siguiente (al nivel máximo, con sus materiales y gil; de 6★ a 7★ con el prisma de la unidad), convertir una copia en su prisma y fragmentos, y vender. `python3 tools/build_unitup.py CARPETA_MST FFBEBATTLE/unitup.dat` y rehacer `items.dat` (ahora con los materiales de despertar, prismas y premios de desafíos) y `ui/` (386 piezas). Prueba: `-DTEST_UNITUP`.
- 27 nov 2026: **Confianza, despertar a NV y EX**: las unidades ganan TMR (30 % de +1 % por misión superada, como el repo) y TMR / STMR al fusionar moogles de confianza o duplicados, con el premio al llegar al 100 %; con la Super Trust completa se despierta a NV, y las NV suben de EX 1 a 3 (nueva pestaña EX: suma sus estadísticas y da sus premios). El grupo ya no admite dos veces la misma unidad. Hay que rehacer `unitup.dat` (FUU3). Prueba: `-DTEST_TRUST`.
- 27 nov 2026: **Expediciones** (nuevo botón **Expedition** del inicio, desde el rango 10; pestañas New / Ongoing / Achievements con L / R): las tres del tutorial (10 s) y luego 3 ofertas que se refrescan gratis cada 24 h (o con 100 lapis o el ticket), hasta 5 en camino a la vez, con el % de éxito del original (las estadísticas totales de las unidades por los pesos de la expedición, más los bonos de equipo, magia o título y el consumible opcional), grados de éxito (gran éxito 20 %, asombroso 5 %: premios extra), EXP para las unidades, puntos y premios de la semana, acelerar con Advance Token (1 h cada uno) y regresar. La **TM Expedition** (Moogle Cave) está siempre: 3 veces al día, siempre sale bien y da TMR según la rareza base. Las unidades de expedición no pueden pelear ni cambiar de equipo, ni gastarse en Enhance. `python3 tools/build_expedition.py CARPETA_MST REPO/source/server FFBEBATTLE/expedition.dat` y rehacer `items.dat` (premios de las expediciones) y `ui/` (407 piezas). Prueba: `-DTEST_EXPD` (rango 10, aceleradores, y las expediciones 360 veces más rápidas).
- 27 nov 2026: **Vision Cards** (nueva pestaña **Cards** en Enhance): las tarjetas que tienes con su nivel, fusionarlas para subirlas (EXP y gil como el original), ponérselas a una unidad (□; las NV tienen el hueco abierto, las demás lo abren con un Master's Card) y lo que dan: sus estadísticas, sus resistencias y sus pasivas por nivel cuando la unidad cumple la condición («Requirement: Male Unit», «FFBE Unit»…). Se consiguen en los premios del EX de las NV, en desafíos y retos, y cada NV invocada trae la suya. `python3 tools/build_vcards.py CARPETA_MST CARPETA_TEXTOS REPO/source/server FFBEBATTLE/vcards.dat` y rehacer `passives.dat` (ahora con las pasivas de las tarjetas), `items.dat` (el Master's Card) y `ui/icons` (`build_icons.py` con los paquetes `sd/visioncard`: iconos de las tarjetas, id + 0x60000000). Prueba: `-DTEST_VC`.
- 27 nov 2026: **Vision Cards, 2.ª parte**: las pasivas que faltaban (eran listas «a,b» en los datos: ahora 1,029 pasivas, ninguna perdida); el **Master's Card** como el original: se cambia por un **Mystery Crystal** (START en la pestaña Cards; en el original es el Special Shop), abre el hueco de unidades de 3★ o más que no sean NV, se quita por 500 lapis (sin tarjeta puesta) y vuelve a tus objetos, se devuelve gratis al despertar la unidad a NV y se pierde si la unidad se gasta; y el **arte de la tarjeta**: SELECT enseña su animación de pixel art con su fondo y su marco dorado. Rehacer `vcards.dat` (`build_vcards.py`), `ui/` (`build_ui.py`, 409 piezas, con `Ver20_visioncard2_common.cpk` en la carpeta de los cpk) y la carpeta nueva `FFBEBATTLE/vcards/` (`convert_units.py … --kind vc` y `pack_units.py … --name vcards --max-mb 24`).
- 27 nov 2026: **Premio por días entrados en total** («Cumulative Login Bonus» del original: 29 premios desde el día 2 hasta el 1,150, con 5,500 lapis en total, tickets, moogles y King Pots; sale tras el premio diario el día que toca) y **Rewards Wheel** completa (gratis, 7 al día, en el grupo Season 4 de Summon; ahora también da los 75 VIP Coin de cada 50 tiradas y la pantalla enseña los premios, las tiradas que quedan hoy y cuántas faltan para el premio de 50). Rehacer `login.dat` (`build_login.py login_calendar.json login.dat 2021-Jun catchup_bonus.json`), `gacha.dat` (`build_gacha.py`) y `ui/` (`build_ui.py`, 420 piezas). Pruebas: `-DTEST_TLOGIN`, `-DTEST_WHEEL`.
- 27 nov 2026: **Tiendas de cambio** (en Summon, L / R hasta «Exchange»): las 205 tiendas del catálogo del repo —VIP Shop, EX Coin Shop y Daily Coin Shop con lapis, los Obnixus Drop, Xenostone Shard, las «Summon Coin» y los cambios de fragmentos del juego—, con su límite y su reposición mensual; el Mystery Crystal sale en varias. Y los objetos ya no se topan todos en 999 (monedas y fichas llegan a 9,999 o 99,999 como en el juego). Nuevos `exchange.dat` (`build_exchange.py REPO CARPETA_MST CARPETA_TEXTOS exchange.dat`) e `itemcap.dat` (`build_itemcaps.py CARPETA_MST itemcap.dat`). Prueba: `-DTEST_EXCHANGE`.
- 27 nov 2026: **Menu** (el botón MENU del inicio): **Items** para ver lo que tienes por pestañas (Items, Materials, Equipment, Materia y Key Items, con icono, cantidad y descripción), **Login Bonus** para ver la lista del premio por días en total cuando quieras, y **Options**.
- 27 nov 2026: **Armado reproducible para beta testers**: `tools/repo_fetch.py` baja del repo de Elvlin solo los archivos que hacen falta (lee el directorio de los 23 paquetes por rango HTTP, sin bajar los ~18 GB) y `tools/build_all.py REPO FFBEBATTLE` corre las etapas indice, mst, datos y batalla (comprobado: salen iguales a los archivos probados, en unos 2 minutos). Guía nueva: `docs/COMO_CONSTRUIR.md`.
- 27 nov 2026: **Todas las escenas de historia, datos comprimidos e ISO**: el repo sí traía las escenas de las temporadas 1 a 4 (`event2/`, `event3/`, `event4/`; antes solo se buscaban en `event/`): ahora hay **1,795 escenas** en vez de 220. Cada mapa guarda sus hojas una vez (`maps/sb/`, `tools/fmp_link.py`) y los mapas y paquetes de sprites van comprimidos: el juego pasa de 13 GB a unos 8 GB. Los efectos de pelea se sueltan de la memoria fuera de las peleas para que quepan los mapas grandes. Nuevo **ISO** (`tools/build_iso.py`, 2.4 GB) + carpeta `ms0:/FFBEPSP/` para los efectos y la partida. Probado en PPSSPP: partida nueva desde el ISO.
- 27 nov 2026: **Los monstruos de eventos que faltaban y el arte de los estandartes**: los 141 monstruos de eventos de Global (Pumpkin Kid, Echidna, Morgana…) salen del volcado público [DaddyRaegen/ffbe_asset_dump](https://github.com/DaddyRaegen/ffbe_asset_dump) (`monster_animated/` y `monster_animated_csv/`, el mismo formato suelto que ya lee `convert_units.py`): 383 monstruos nuevos en `monsters/monsters2_NN.pak` y **13,988 misiones** (antes 13,515; ya no queda ninguna sin sprites). Y cada estandarte de invocación enseña su arte (`tools/build_gacha_art.py` → `gacha/art/<id>.fmp`, los 1,119): miniatura en el panel y SELECT para verla grande.
- 27 nov 2026: **Buzón** (MENU → Mailbox): las **85 unidades gratis de eventos** de Global (Jill Warrick, Princess of Liberty Ashe, Magitek Armor Terra…; `free_event_units.json` del repo) llegan una vez al abrirlo, y la primera fusión de una unidad idéntica en una 7★ manda el «Special Fusion Bonus». ✕ recibe una, △ todas. Nuevo `mail.dat` (`tools/build_mail.py REPO CARPETA_MST mail.dat`).
- 27 nov 2026: **Ya se pueden todas las invocaciones**: las **56 cajas de raid** (premios contados que salen sin reponer; ← / → sacar 1 o 10, START la caja siguiente cuando ya salieron los destacados; se pagan con la moneda de la raid), el **5★ Select** (eliges la unidad por 10 tickets o su prisma por 8; □ cambia) y **Standard Summon+** con **puntos de amigo** (Forzado por la PSP: sin amigos, cada misión superada da 10 puntos, como llevar un compañero en el original). Nuevos `box.dat` y `select.dat` (los escribe `build_gacha.py`). Pruebas: `-DTEST_BOX`, `-DTEST_SELECT -DTEST_BANNER=9200030`, `-DTEST_FRIEND -DTEST_BANNER=1`.
- 27 nov 2026: **Animación de invocación**: al invocar se ven los efectos del original (rayos y puertas de luz; el color y la cantidad de bloques dependen de la rareza más alta que salió, con la regla del juego: el patrón de ese estandarte o, si no tiene, el de menor id). En los bloques que en el celular piden tocar la pantalla aparece «X: tap»; START salta toda la animación y la opción *Summon animation: Off* la quita. Forzado por la PSP: el efecto es vertical (para pantalla de celular) y se ve centrado a lo alto de la pantalla, con franjas negras a los lados. Nuevos `gachafx.dat` (lo escribe `build_gacha.py`) y 15 efectos `fx/gacha__*.fbe` horneados con BISHAMON como los de pelea.
- 27 nov 2026: **ISO nuevo** (`FFBE_PSP.iso`, 2.43 GB, 6,312 archivos) con todo lo agregado hoy: las escenas de historia, los monstruos de eventos, el arte de los estandartes, el buzón, las cajas, el 5★ Select y la animación de invocación. `fx/` sigue yendo aparte en `ms0:/FFBEPSP/fx/` (sin esa carpeta el juego funciona igual, solo sin efectos de pelea ni animación de invocación). Probado en PPSSPP: arranca y el buzón trae las 85 unidades.
- 27 nov 2026: **Clash of Wills completo** (las 35 temporadas, 175 misiones): al elegir una misión de Clash se abre la preparación, donde escoges el **nivel del jefe** (1-99, cada misión cubre 20 niveles y solo hasta el que ya superaste + 1) y los **gambits** (más vida o ataque al enemigo, menos resistencias al grupo… cada uno da % de puntuación y cuesta puntos: la suma de los niveles EX de las NV de tu grupo de Clash). Al ganar: **puntuación** (récord por temporada), los **premios de cada nivel** superado (llega un aviso al buzón) y **Fortuna**: 3 premios al azar, eliges uno para tus 4 huecos y «Collect» (△) te los da; □ en la lista abre Fortuna. Además, las 719 misiones que el repo arma con su encuentro reconstruido de Global (en lugar de las fases del MST) ahora usan ese encuentro, como el repo: por ejemplo, TFA Morgana Tier 1 pasa a ser contra **Vestige of Morgana**. Nuevo `tfa.dat` (`tools/build_tfa.py REPO CARPETA_MST tfa.dat`); cambian battle.dat, missions.dat, music.dat y scripts.dat.
- 27 nov 2026: **Copia de seguridad de la partida**: el juego escribe primero `save.new` y, solo si salió entero, la partida anterior pasa a `save.bak` y la nueva a `save.dat`. Si `save.dat` falta o está dañado (se cortó la luz o se sacó la memoria a mitad), carga `save.new` o `save.bak`. Probado en PPSSPP: sin `save.dat` se recupera la partida de `save.bak`. También la partida del EBOOT y la del ISO ya no se mezclan (antes, sin `save.dat`, el EBOOT podía cargar la del ISO de `ms0:/FFBEPSP/`). **build_all.py** gana la etapa `sprites` (unidades, monstruos —también los de eventos de Global del volcado público, con git—, fondos y Vision Cards, ya comprimidos) y los espers en la de batalla, además de `tfa.dat`.
- 27 nov 2026: **build_all.py** gana las etapas `sonido` (música, efectos de sonido y sonidos de batalla), `interfaz` (piezas, fuente, iconos, fuentes de números, rótulos de batalla) y `videos` (videos de invocación); comprobadas contra lo de la PC (byte a byte, o igual al descomprimir). Solo falta encadenar la de `mapas` (y los efectos de pelea, opcionales). De paso se arreglaron cosas que solo salían a mano: las Vision Cards, el video 10101 (Siren, en `Ver12_beastmovie1_common.cpk`, en minúsculas), `espers.dat` (iba a `espers/`) y los rótulos de batalla (`maps/fonts` → `fonts`). **Música y sonido nuevos en tu PC**: 16 pistas que piden los datos y faltaban (ambientes `bg_Cave`, `bg_Lava`, `bg_River`…, la del pueblo de Furiko, Black Jack…), el efecto `c473` y `battlese.dat` con los sonidos de los 650 monstruos de los encuentros reconstruidos.
- 27 nov 2026: **build_all.py arma ya el juego completo** (menos los efectos de pelea BISHAMON, opcionales): nueva etapa `mapas` (`tools/build_mapas.py`: pueblos con sus eventos, personajes de campo, exploraciones, las 1,795 escenas, mapas del mundo, del Vórtice y de World of Visions, efectos de mapa y todo comprimido; reanudable con `--desde`). Comprobada contra la PC: towns.dat, story.dat, anims.dat, areamap.dat, storysub.dat y gate.dat byte a byte; pueblos, escenas, bases de escenas, mapas del mundo, Vórtice y World of Visions iguales al descomprimir. **Más completo en tu PC**: los efectos de 71 animaciones de mapa que piden las escenas de las temporadas 2 y 3 (Omega Weapon, el Phantom Train, el chocobo de carga…; en la PC los efectos se habían hecho antes que esas escenas), las imágenes de los efectos en su versión más nueva (`Ver26_mapEffect1_common_tutorial`), los 6 personajes de campo que faltaban (102 y 5 de unidades) y las exploraciones con el ancho total de sus hojas partidas (sin él, en las hojas anchas los sprites tomaban la tira equivocada). Por fidelidad también se dejaron los 1,010 efectos de sonido. Probado en PPSSPP: la escena 1309001 (capítulo 2, episodio 7) con su efecto de Omega Weapon.
- 27 nov 2026: **Videos de la historia y escenas que faltaban.** Los 7 videos de `sd/movie` (op_clip, WAP, LED, LOP, OPA, LCB3, storyevent1014) y BMT000 van en `movies/` (73 MB, dentro del ISO) con `tools/build_story_movies.py` (etapa `videos` de build_all): **op_clip** sale al empezar partida nueva (antes de la pelea del tutorial), **WAP** al viajar entre Lapis y Paladia en el mapa del mundo, y **LED/LOP/OPA/BMT000** donde los piden los guiones (comando 0x74). Las escenas 1721702, 1721703 y 1800226 ya están. Arreglos que salieron al probar el final de la temporada 1 (escena 1363008) en PPSSPP: la escena se quedaba parada a media plática (dos movimientos del mismo personaje en un lote ahora van uno tras otro, y la ✕ es del mensaje aunque vaya detrás de un movimiento), los fundidos usan su color (el blanco antes de LED), un cambio de submapa al final del guion ya no termina la escena (antes se saltaba **los créditos** y LOP), y el cambio de submapa ya no espera un negro que nunca llega. Ahora se ve completo: LED → créditos (casi 3 min) → LOP → «To the next season». **Arreglado también**: los videos de invocación de los espers no salían desde que el juego busca archivos en dos carpetas (la ruta se cortaba a 3 letras). Faltan en el repo (no se pueden recuperar): LFA_lapis2v2, LOP_4th_lapis3, LOP_world_lapis3 y lapis3_LOP_4thOP_kiridashi; LCB3 y storyevent1014 solo los enseña la videoteca (Library), que aún no está.
- 27 nov 2026: **La Library (Guides) ya está**: Menu → Guides, con las 10 guías del original en su orden (Item, Material, Equipment, Ability, Recipe, Unit, Monster, Esper, Gallery, Vision Card) y todo el maestro de cada una (593 objetos, 2,219 materiales, 4,102 equipos, 1,561 materias, 1,892 recetas, 3,282 unidades, 2,960 monstruos, 20 espers, 10 fondos, 341 Vision Cards); lo que aún no tienes sale como «???». Se registra solo: lo que tienes al guardar y cada monstruo que vences. Cada entrada trae su número, nombre, datos (estadísticas máximas de la unidad, tipo y estadísticas del equipo, materiales de la receta, raza del monstruo, invocaciones del esper…) y su texto del juego; la unidad, el monstruo, el esper y la Vision Card con su sprite (✕ cambia la animación de la unidad; en el esper, ✕ pone su video de invocación) y los fondos de la galería a pantalla completa. △ salta al siguiente que ya tienes. **Añadido en la PSP**: al final de la galería, los videos LCB3 y storyevent1014, que el juego trae pero nunca enseña. Probado en PPSSPP: Unit Guide (Rain), Esper Guide (Siren y su video), la galería y el Monster Guide (Steel Bat registrado al vencerlo).
- 28 nov 2026: **Cómo instalar en la PSP real (cambia)**: el ISO dio el error 80010002 en la PSP-3000 y, revisando ARK-4, además no le daría la memoria grande (ARK solo la da a los homebrew del Memory Stick, no a los ISO; el juego necesita más de 24 MB). Ahora va como homebrew: la carpeta `FFBEBATTLE` (sin `fx`) en `ms0:/PSP/GAME/FFBEBATTLE/` y `fx` en `ms0:/FFBEPSP/fx/` (donde ya estaba). El ISO queda solo para PPSSPP. **Icono, imagen y fondo del menú de la PSP** (ICON0, PIC0, PIC1 del arte de portada de la galería del juego, `tools/build_xmb_images.py`) y el título pasa a «FFBE PSP». En la carpeta del PC se movieron a `_to_delete/junk_ffbebattle` los EBOOT de prueba, copias de partidas y archivos de depuración.
- 28 nov 2026: **Videos de Limit Burst y los que «faltaban»**: los videos de las temporadas 2 y 3 (LFA_lapis2v2, LOP_4th_lapis3, LOP_world_lapis3, lapis3_LOP_4thOP_kiridashi) sí estaban en el repo, en `sd/unit/Ver5_movie_sg_common.cpk`: ya salen en las escenas 1600902/1600903, 1700103/1700104 y 1750305. Y **113 videos de Limit Burst** (279 LB de unidades como Dark Rain, Radiant Lightning, Crown Prince Noctis o Cloud de Advent Children): salen antes del LB en la pelea, como en el original, con la nueva opción **LB Movie** (Options → Battle Settings) para quitarlos, y en Guides → Unit Guide con □. Nuevos `tools/build_lb_movies.py` y `lbmovies.dat`; `movies/` pasa de 8 a 138 videos (1 GB). Faltan 7 de LB que el repo no trae (5 solo de Japón y 2 de colaboraciones japonesas). La galería suma 4 videos que el juego trae sin usarlos (6th_story1, 6th_story4_a, 6th_story4_b, LSA_lapis4new); 6th_story2/3/4 eran LB repetidos y no van. Probado en PPSSPP: el LB de Dark Rain y las opciones.
- 28 nov 2026: **Arreglos de la prueba en la PSP real y lo que faltaba de los menús**. *Sonido*: búfer doble y `sceKernelDcacheWritebackRange` antes de mandar cada bloque (la interferencia era el audio leyendo datos que seguían en la caché), y la CPU a 333 MHz. *QUEST CLEARED* y los demás rótulos grandes (BREAK, jefe, victoria) caben en el campo: van a 340/640 en vez de 0.75. *Unidades*: en la ficha (Units) se usa el sprite que ya está cargado del grupo, sin otra copia en memoria. *Cargas*: los iconos se leen como mucho 2 archivos por cuadro (caché de 16) y lo que no carga ya no se vuelve a buscar en la Memory Stick en cada cuadro (mapas de región, estandartes, efectos de mapa, vista previa); al pelear o volver al inicio se sueltan los fondos de los mapas y los efectos que no se usan (hasta ~5 MB). *Controles*: el stick analógico mueve como la cruceta y la cruceta mantenida se repite en los menús. *Nuevo*: **Help** en MENU con los 64 tutoriales con imágenes del juego (F_PICTURE_STORY_MST: Battles, Units, Espers, Exploration Maps…), que además salen solos una vez en su pantalla como en el original (`tools/build_tutorials.py`, `tutorials.dat` + `tuto/`, 6 MB); **guía de la historia** («Next: Latius Woods (Grandshelt Isles)» en el inicio y la misión que sigue en el menú de misiones); **Save Data** en Options (3 ranuras, la copia anterior, cargar —reinicia el juego— y partida nueva); **AUTO** en la pelea (SELECT; huir pasa a L + SELECT). Para diagnosticar en la PSP: L + R + SELECT enseña la memoria, y `log.txt` apunta los mapas que no cargan.
- 28 nov 2026: **Options como en el original**: la pantalla ahora es una lista que se desplaza con las secciones y nombres del juego (MENUSETTING_*): *Sound* (BGM / SFX Volume), *Dialogue Options* (**Auto**: los mensajes pasan solos; **Skip**: START salta las escenas de historia —se corren enteras a toda prisa, así sus premios e interruptores quedan— y los diálogos de batalla; **Speed Settings**: Normal / Fast para Auto), *Exploration Options* (**Background Effects**: los efectos de los mapas en pueblos y exploraciones), *Battle Effect Options* (**Battle Effects**, **Esper Effects**, Summon video (PSP), **Limit Burst Display**, **Continuous Auto-Battle**, **Auto Limit Burst**, **Chain Damage Multiplier Display**, **Unit Status Effect Display**), *World Movement Settings* (**Movement Display**: el video al ir entre Lapis y Paladia) y Save Data. Se guardan en los bits libres de OPT1 (las partidas de antes quedan con lo de fábrica). Lo que es de un teléfono o de un servidor (tocar para moverse, la cruceta en pantalla, grabar video, notificaciones, cuentas, idioma, gráficos HD, borrar descargas, proteger o guardar unidades, repetir misiones) no va. Probado en PPSSPP: la lista, Auto en una escena (1001006) y Skip.
- 28 nov 2026: **Repositorio público**: README nuevo para jugadores (qué trae, requisitos, instalación rápida, recomendaciones, controles, limitaciones, cómo reportar), `docs/INSTALACION.md` (PSP, PSP Go, PPSSPP, actualizar, qué hacer si falla), plantillas de Issues (reporte de falla con la memoria de L + R + SELECT, `log.txt` y `save.dat`; opinión / sugerencia), `.gitignore` que deja fuera los compilados y cualquier dato del juego. El README de antes pasa a ser esta bitácora (`docs/DESARROLLO.md`) y `docs-analisis.md` pasa a `docs/ANALISIS.md`. El Release lleva solo el EBOOT (`FFBE-PSP-beta-2026-11-28.zip`); los datos se arman con `build_all.py`.
- 28 nov 2026: **Cadenas con habilidades y letra nueva**. *Cadenas*: como en el original (deslizar a la derecha, elegir la habilidad y la ventana de la unidad se queda con ella hasta tocarla), en el menú △ ahora □ deja la habilidad **lista** (sale su nombre en la ficha de la unidad); ✕ sobre esa unidad la usa, y **R** suelta a todos los que faltan escalonados (6 cuadros entre uno y otro, dentro de la ventana de cadena de 20): los que tienen habilidad lista la usan y los demás atacan; AUTO también las usa. No se pueden dejar listas las de un solo aliado, las que piden elegir objeto, las de espera y la invocación. *Letra*: `ui/font.uif` sale de **M PLUS Rounded 1c Bold** (OFL) a 10 px con sombra de 1 px en lugar de FOT-SkipStd-E a 9 px con contorno (en la PSP se empastaba); `build_uifont.py --sombra` y build_all la baja de google/fonts. Probado en PPSSPP: dos Lasswell con Blizzard listo + R → los dos lanzan Blizzard (MP 157→154 y 161→158) y los demás atacan en cadena.
- 28 nov 2026: **EBOOT de diagnóstico y versión en inglés**. La PSP del usuario se apagaba unos segundos después de abrir el juego (en PPSSPP arranca bien y el código del arranque no cambió desde la versión que sí corrió; él había subido la velocidad de la CPU en ARK). Para saber dónde se cae en la PSP real: compilando con `-DBOOTLOG` el juego apunta en `log.txt` cada carga del arranque (`MEMLOG`), `progress_load`, `load_party`, el fondo y los primeros cuadros y cada cambio de pantalla, con la memoria usada; va en el Release como `diagnostico/EBOOT.PBP`. Las guías dicen que no se suba la CPU de 333/166. Repositorio en inglés: [ffbe-psp-en](https://github.com/raulhernandezca22-sketch/ffbe-psp-en), el mismo código con README, INSTALLATION.md, BUILDING.md y las plantillas de Issues en inglés.
- 29 nov 2026: **Armado más resistente en Windows**. Primer reporte de un beta tester (Issue #1 de ffbe-psp-en): en Windows la etapa *sprites* se caía con `git checkout ... returned non-zero exit status 255` al bajar del clon parcial de DaddyRaegen/ffbe_asset_dump los monstruos de eventos (lotes de 200 archivos que git pide al servidor en ese momento). Ahora `checkout_dump()` baja en lotes de 50 con 3 reintentos (con `core.longpaths` y HTTP/1.1), si un lote falla prueba archivo por archivo, salta lo que ya está en disco y, si algo no baja, sigue sin esos monstruos (son opcionales) e imprime el motivo de git. Un clon a medias se borra y se repite. Además `build_all.py` revisa antes de empezar Python 3.10+, Pillow, numpy, git, curl, ffmpeg (si va sonido o videos), que REPO sea un clon de exvius-offline y el espacio libre, y avisa en inglés y español. COMO_CONSTRUIR.md / BUILDING.md tienen una sección «Si el armado falla». Probado contra el volcado real (lote bueno, ruta inexistente que falla y se salta, segunda corrida sin pedir nada).
- 30 nov 2026: **exvius-offline v0.1.93 rompió la etapa batalla**. Elvlin publicó v0.1.92 y v0.1.93 (29 nov) y algunas tablas `.tsv` de `source/server/content/battle` pasaron de la cabecera `# {json}` a `#{json}` sin espacio; todas las herramientas leían la cabecera con `lines[0][2:]`, así que json leía solo `"table"` y fallaba con `JSONDecodeError: Extra data: line 1 column 8 (char 7)` (Issue #2 de ffbe-psp-en, dos personas). Ahora las 10 lectoras (build_battle_data, encounters, build_missions, build_items, build_passives, build_explorations, build_bgm, build_battle_se, build_battle_fx, bishamon/prio) usan `lines[0].lstrip('#').strip()` y además pasan CRLF a LF (Git for Windows saca los archivos con CRLF por `core.autocrlf`). Probado contra v0.1.93: indice, mst, datos y batalla completas (también con los encuentros reconstruidos y con todas las tablas en CRLF: battle.dat sale idéntico). Del Issue #1: el zip «Source code» del Release se queda congelado en la fecha del Release, así que quien lo vuelve a bajar sigue con el error viejo; el README ahora dice que se usen las herramientas de la rama main (`git clone` o *Download ZIP*).
- 30 nov 2026 (2): **El volcado de monstruos ahora baja por HTTP**. En el Issue #1, ya con las herramientas nuevas, git en Windows seguía sin poder pedir los blobs del clon parcial (`error: unable to read sha1 file of monster_animated/...`). `checkout_dump()` ahora baja cada archivo directo de raw.githubusercontent.com con curl (lotes de 40, `--retry 3`, el mismo commit que el clon) y solo usa `git checkout` para lo que no baje así. Un archivo cuenta como bajado si no está vacío y, si es .png, si Pillow lo abre entero; así una descarga cortada se vuelve a pedir en la siguiente corrida. (No se usa `git ls-tree -l` para comparar tamaños: en un clon `blob:none` eso baja todos los blobs.) Probado: 13 archivos en 11 s, una ruta inexistente que falla y se salta, un .png truncado que se repara, y una tercera corrida que no pide nada.
- 1 dic 2026: **Tres fallas más del armado en Windows** (Issues #1 y #3 de ffbe-psp-en; ya pasan todas las demás etapas). (1) Etapa sonido: `build_se.py` dejaba abierto `a.wav` (`wave.open` sin cerrar) al salir de la carpeta temporal y Windows no deja borrarlo (`WinError 32`), así que fallaban todos los efectos; ahora se cierra con `with` (lo mismo en `build_bgm.py`) y `build_se.py` sale con código 1 si algún sonido falló. (2) Etapa videos: el IMA ADPCM se compilaba con `gcc` (`ima.c`) y en Windows no hay compilador (`FileNotFoundError: [WinError 2]`); ahora `build_se.ima_py()` hace lo mismo en Python (idéntico byte a byte a `ima.c` en 12 casos de prueba; ~3 M muestras/s) y solo se usa el C si hay gcc/cc fuera de Windows. (3) Seguir donde se quedó: `build_all.py` guarda en `_trabajo/etapas_hechas.json` las etapas que terminaron sin error y al volver a correr se las salta (`--todo` rehace todo; `--etapas X` corre X aunque ya esté); `repo_fetch.py get` guarda en `SALIDA/.bajados.json` de dónde salió cada archivo para no volver a bajar los comprimidos (antes las MST, 284 MB, se bajaban en cada corrida). Probado: segunda corrida de mst con 0.0 MB nuevos y etapas hechas saltadas. Guías: cómo correr solo `--etapas sonido,videos` y cómo guardar la salida con `Tee-Object`.
