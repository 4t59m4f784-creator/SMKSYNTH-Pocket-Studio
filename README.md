# SMKSYNTH Pocket Studio — C4.2

Candidato para Nintendo New 3DS XL. O 3DSX abre no Homebrew Launcher, e o CIA usa o mesmo Title ID da C2. Use o FBI para instalar pelo QR. O simulador HTML executa as mesmas telas, o sequenciador e o DSP em WebAssembly. Abra o arquivo no navegador e toque na janela para ativar o áudio. O simulador guarda seus projetos no próprio navegador.

## Launcher e arranjo na C4

- PLAY abre ao iniciar, criar ou restaurar um projeto. A aba SONG abre em ARRANGE durante uma canção e em PATTERNS durante um pattern. Com o transporte parado, volta à última subaba usada entre PATTERNS e ARRANGE. A grade seleciona o pattern parado e enfileira em PLAY para o fim real do pattern. Toque novamente no atual ou no enfileirado para cancelar. STOP limpa a fila.
- Em ARRANGE, a tela superior mostra até 12 seções por página e a inferior edita a seção em foco. Use D-Pad para navegar, PREV/NEXT para avançar uma seção e SELECT para trocar as telas. PLAY SONG e START em ARRANGE executam as seções na ordem do arranjo. Em PATTERNS, PLAY e START iniciam o launcher.
- COLOR abre as oito cores fixas. A stylus atualiza a prévia, APPLY confirma e CANCEL descarta. A cor segue o pattern nas ocorrências de SONG e nas duplicatas. Slots vazios têm aparência neutra.
- LENGTH aceita 16 a 128 steps. EXTEND deixa os novos steps vazios e REPEAT copia as quatro tracks com gates, durações e arpejos. Na tela SOUND, o toque que abre a página é capturado até levantar a stylus.

## Edição em tempo real na C3.4

A tela SOUND atualiza só o patch da parte ou os parâmetros de FX. Tempo, swing, Song e a edição dos steps também usam atualizações parciais. As notas e o estado de reprodução continuam ativos durante os ajustes.

## Novidades da C3

- Em **PLAY → P01 → LENGTH**, escolha 16 a 128 steps (de 16 em 16) com o transporte parado. **EXTEND** cria a extensão vazia. **REPEAT** copia os eventos das quatro pistas a partir do bloco original. Ao encurtar um pattern, confirme a remoção dos eventos além da nova fronteira. **CANCEL** mantém o pattern.
- No PLAY, **Y** abre **PATTERNS** e **A** abre **LENGTH**. Dentro do diálogo, use esquerda/direita para o tamanho, cima/baixo para a operação, **A** para confirmar e **B** para sair.
- O slider físico controla a profundidade do rastro no osciloscópio panorâmico superior. **SELECT** troca as telas. Na tela inferior, o panorâmico funciona em 2D.
- A C3 usa o mesmo formato .smksong v2. A leitura de projetos C1 continua disponível.

## REC e arpejador na C3.3

- Durante REC, as notas novas e as durações atualizadas chegam ao áudio em pequenas mensagens.
- Se o ARP estiver ligado, inicie o transporte e toque no teclado ou nos pads. O REC registra as notas que saem do ARP com a velocidade, o início dentro do step e o gate. O playback toca essas notas diretamente. O arpejo ao vivo tem prioridade na mesma track enquanto o pad ou tecla estiver ativo.
- O STEP mostra as notas capturadas. Apagar uma célula apaga todas as ocorrências da mesma altura naquele step. O ajuste de velocidade atua nessas ocorrências. Cada parte de um pattern pode armazenar até 512 notas de arpejo.
- Projetos C1 a C3.2 continuam legíveis. A C3.3 grava .smksong v4. Use SAVE AS para manter uma cópia no formato antigo.

## Mixer na C3.2

Volume, pan, mute, solo e sends atualizam os controles do mixer na thread de áudio sem copiar o projeto completo a cada movimento.

## Gravação ao vivo na C3.1

- Com REC armado e o transporte rodando, o início é quantizado no step mais próximo pelo relógio do sequenciador, incluindo o swing.
- Notas e acordes Analog guardam a duração da entrada até a soltura, ou até encerrar o HOLD. O novo gate é individual por nota e tem resolução de 1/16 de step. O limite atual é de 128 steps por nota. A troca de seção ou pattern encerra as notas da seção anterior. O mesmo pattern pode sustentar notas através da repetição.
- Projetos C1 e C2/C3 continuam legíveis. Ao salvar, a C3.1 grava .smksong v3. Use SAVE AS se quiser manter a versão anterior do projeto.
- Para conferir no 3DS, arme REC, toque próximo à virada, depois segure um acorde por pelo menos quatro steps. Pare, volte ao início e reproduza. Valide a posição do ataque e ouça se o acorde sustenta e para ao soltar, sem repetir o ataque.

## Compor e salvar

1. Abra **SYS → PROJECT MANAGER → NEW** para iniciar uma música limpa ou **OPEN** para abrir uma existente. Escolha um projeto pelo toque ou pelo D-pad e confirme com **A**.
2. Use **PLAY → P01** para escolher um dos 16 patterns. Cada pattern tem quatro pistas e 16 a 128 steps. **NAME** nomeia o pattern. Use **STEP** para notas e **DRUM** para bateria.
3. Em **SONG**, selecione o pattern atual e toque em **ADD** para inseri-lo depois da seção selecionada. **DUP** copia a seção. Edite pattern, repetições, transposição, BPM e mutes por pista. Toque no campo BPM para retornar ao andamento do projeto. **UP** e **DOWN** mudam a ordem.
4. Ative **MODE SONG** e inicie a reprodução. Ela começa na primeira seção e avança só ao terminar o pattern e suas repetições. **LOOP** volta à primeira seção. Sem loop, o transporte termina ao fim da música. Em **MODE PATTERN**, o transporte repete o pattern atual.
5. Use **SAVE** para atualizar o projeto e **SAVE AS** para criar uma cópia independente. Projetos incluem timbres completos, mixer, notas, bateria, arranjo e acordes. Os arquivos ficam em /3ds/smksynth/songs no cartão SD. O salvamento cria uma revisão anterior .bak para recuperação.

## Tocar e montar acordes

- **CHORD** preserva as sugestões por tonalidade e modo. **BUILD CHORDS** abre 16 pads que pertencem ao projeto.
- Escolha um pad e toque nas teclas para alternar as notas. **OCT−/+** muda a região sem apagar a seleção. Cada pad aceita até oito notas MIDI absolutas. A alocação de vozes da engine continua a mesma, com oito vozes Analog compartilhadas.
- **PREVIEW** toca a seleção temporariamente. **OPERATIONS** abre CLEAR, REVERT, COPY, PASTE, RENAME e DELETE. **SAVE CHORD** confirma o pad em memória. Salve o projeto para gravá-lo no cartão.
- **CUSTOM PADS** toca os acordes na track Analog selecionada. Com ARP desligado, em REC, as notas são copiadas para o step e futuras edições no pad preservam a sequência gravada.
- **HOLD** sustenta o acorde ao ir para **KEYS** ou **XY PAD**. Tocar outro acorde substitui o anterior. Trocar de track, selecionar outro pattern manualmente ou abrir outro projeto libera as notas ativas. Em transições automáticas, um acorde sustentado continua quando a track permanece melódica. **PANIC** libera todas as notas.

## XY e timbres

Em **KEYS → XY PAD**, a stylus controla cutoff no eixo X e ressonância no eixo Y. Ao soltar, o filtro volta ao timbre. **HOLD XY** conserva a posição na página. **RESET** restaura o timbre, e o atalho **KEYS** volta à tela do teclado. O gesto atua sobre o som em tempo real durante a reprodução. É temporário e não altera o arquivo do timbre ou do projeto.

Use **SOUND → SAVE PRESET** e toque no nome para editá-lo. **SAVE AS NEW** cria um preset pessoal. **OVERWRITE** lista os presets pessoais da engine e pede confirmação. Os timbres de fábrica ficam protegidos. O nome da track abre o navegador, com abas **FACTORY** e **PERSONAL**. A biblioteca pessoal é independente das músicas. O projeto continua reproduzindo o timbre salvo após alterações nessa biblioteca.

O teclado de texto QWERTY é compartilhado por todas as ações de nomeação. Inclui maiúsculas, minúsculas, números, símbolos, acentos, cursor, Backspace, Cancel e OK. Foi implementado na interface do app para compartilhar o fluxo entre CIA, 3DSX e navegador e manter a interação na mesma tela, sem abrir o applet de teclado do sistema. Nomes aparecem na interface em UTF-8. Arquivos usam identificadores estáveis compatíveis com FAT.

## Compatibilidade e formato

A C4 abre projetos v1 a v4 e grava o formato v5. Projetos C1 abrem com o arranjo e o banco de acordes vazios. O formato v5 mantém o CRC32 e a cópia de segurança no cartão. Use SAVE AS para preservar a cópia legível pela edição anterior.

## Compilar e testar

Em Linux, instale o grupo devkitPro 3ds-dev, Python 3 com Pillow, makerom e bannertool. As builds utilizam devkitARM GCC 16.1, makerom revisão d52c2b0 e bannertool 1.2.2.

```sh
make -j4 all cia DEVKITPRO=/opt/devkitpro
make host-test
python3 tools/preview.py --zig zig --output SMKSYNTH-Pocket-Studio-C4.2-Preview.html
```

A versão web usa armazenamento local do navegador. Para um teste completo de instalação, saída pelos alto-falantes, latência da stylus e carga de áudio, use um New 3DS XL físico.
