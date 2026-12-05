# Manual do Pocket Studio

## Tela e navegação

**PLAY** abre com o projeto e mostra o pattern, o transporte e as partes. A tela superior exibe o osciloscópio panorâmico. O slider 3D ajusta a profundidade do rastro. **SELECT** troca as telas, e a stylus atua na tela inferior. **L/R** percorrem as abas. **ZL/ZR** selecionam a track. Use o direcional para navegar e o analógico para alterar valores nas telas que aceitam esse controle.

## Partes, timbres e mixer

Use **SOUND** para editar o timbre da parte. Toque no nome da track para acessar presets **FACTORY** e **PERSONAL**. Em **SAVE PRESET**, escolha **SAVE AS NEW** ou **OVERWRITE** para os presets pessoais. Em **MIX**, ajuste volume, pan, mute, solo e sends. **KEYS → XY PAD** controla cutoff e ressonância em tempo real. Use **HOLD XY** para sustentar a posição e **RESET** para voltar ao timbre.

## Patterns, gravação e canções

- **PLAY → P01** abre o launcher de patterns. Cada pattern tem quatro pistas e aceita 16 a 128 steps. Use **LENGTH → EXTEND** para acrescentar steps vazios ou **REPEAT** para copiar o material. Editar o comprimento exige transporte parado. **STEP** edita notas e **DRUM** edita bateria.
- Arme **REC** e inicie o transporte para capturar notas ao vivo. O sequenciador determina a posição no pattern e registra a duração das notas. O arpejador em REC grava as notas que ele gera.
- Durante a reprodução, escolher outro pattern o enfileira para a fronteira do pattern atual. **STOP** limpa a fila. Use **COLOR** para marcar patterns.
- Em **SONG → ARRANGE**, adicione patterns com **ADD**, ajuste repetições e ordem e use **PLAY SONG** para tocar o arranjo. **PREV/NEXT** navegam por seções. Em **PATTERNS**, o transporte toca o launcher e repete o pattern atual.
- Em **CHORD → BUILD CHORDS**, monte acordes com a stylus, salve no pad e guarde o projeto. Use os pads da parte Analog para tocar e **PANIC** para liberar notas sustentadas.

## Projetos no cartão SD

**SYS → PROJECT MANAGER** abre, cria e salva músicas. **SAVE** atualiza e **SAVE AS** cria uma cópia. Os arquivos `.smksong` ficam em `/3ds/smksynth/songs/`. Faça backup da pasta `/3ds/smksynth/` antes de atualizar. Presets pessoais e projetos são armazenados separadamente.

## MIDI com SMKSYNTH no SMK-37 Pro

Use o fluxo de [Wi-Fi direto do guia rápido](quick-start.pt-BR.md#toque-com-o-smk-37-pro). O firmware WM4 foi o usado na validação. A tela **SYS** também aceita um endereço manual na opção **MIDI WI-FI IP**.

| Modo em SYS | Destino |
|---|---|
| **A1 B2 C3 D4** | Canais MIDI 1, 2, 3 e 4 tocam as partes A, B, C e D. |
| **CURRENT PART** | As notas recebidas tocam a parte selecionada. |

Inicie o transporte do Pocket Studio para gravar. As notas recebidas e o transporte do sequenciador são independentes. O Wi-Fi direto pode ficar ligado enquanto o Bluetooth do teclado controla outro aparelho compatível.

Se a rede do teclado não conectar no 3DS, confira o nome e a senha mostrados no SMK e reinicie o console antes de recriar a conexão. Se o 3DS já entrou na rede, confira **SYS → DIRECT WIFI** e se o teclado mostra **MIDI CONNECTED**. O teste de internet do sistema pode falhar na rede local do teclado.
