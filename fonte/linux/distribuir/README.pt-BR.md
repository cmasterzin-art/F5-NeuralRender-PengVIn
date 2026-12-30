# F5 Neural Rendering no PengVIn (Linux), versão de teste

[English](README.md)

Porte para Linux do [F5 de JanBlade](https://github.com/janblade/OptiScaler-F5-DLSSNR-Multipass) v0.1.43, ligado ao PengVIn. É um projeto da comunidade, sem relação com JanBlade, PengVIn ou NVIDIA.

## Você precisa de

- **GeForce RTX 40 ou RTX 50.** O desenvolvimento é feito numa RTX 5070, e um testador já rodou numa RTX 5070 Ti. As outras são experimentais: antes de instalar, o instalador roda a rede na sua placa e só continua se o resultado bater com o da 5070. RTX 20 e RTX 30 não funcionam.
- **Ou Radeon RX 7000 ou RX 9000, ainda experimental.** Veja [AMD](#amd-experimental) abaixo: os passos são outros.
- PengVIn já instalado e abrindo o jogo, com o driver NVK dele e **DLSS** como upscaler. Esta versão foi compilada e testada no PengVIn `d0ee89f1` (o patch também aplica na `8462b442`); em outra, o instalador avisa se não servir.
- Um Linux recente (glibc 2.43 ou mais nova), com `git`, `cargo`, `cc`, `glslangValidator`, `python3` e `numpy`.
- **A sua cópia da `nvngx_dlssnr.dll`, versão 310.9.16.** Ela não vem aqui porque é da NVIDIA e não pode ser repassada. O instalador confere a versão.

## Instalar

1. Baixe o ZIP em [Releases](https://github.com/cmasterzin-art/F5-NeuralRender-PengVIn/releases), extraia e coloque a `nvngx_dlssnr.dll` na pasta.
2. Feche o jogo e o launcher, abra um terminal nesta pasta e rode:

```bash
bash install.sh
```

O instalador está em inglês. Ele gera a rede a partir da DLL, testa a rede na placa e compila o PengVIn com o F5. A compilação usa todos os núcleos do processador (menos, se houver pouca memória livre) e leva alguns minutos, mais na primeira vez. Depois disso esta pasta pode ser apagada.

Já tem uma versão anterior do mod? Faça o mesmo com o ZIP novo. Suas opções ficam. Vindo da 0.4 ou anterior, ponha a DLL na pasta mais uma vez, porque a rede do Preset A precisa ser gerada a partir dela.

## AMD (experimental)

**Testadores já rodaram este mod no jogo com placas RX 9000**, os últimos com versões de teste da 0.6.1 numa RX 9060 XT de 8 GB e numa de 16 GB. Aquelas versões estavam bem mais lentas do que deviam: uma etapa do próprio F5 gravava cerca de 4 KB de memória temporária para cada pixel, várias vezes por quadro. Esta versão corrige isso. A correção foi conferida com o driver Mesa da AMD simulando placas RX 7000 e RX 9000, o que não desenha nada, e numa RTX 5070, mas **ainda não numa placa AMD de verdade**. A série RX 7000 ainda não foi testada numa placa de verdade, então salve o que estiver fazendo antes.

Na AMD, o menu e os passes do F5 rodam em volta da rede do [DLSSNR-AMD](https://gitlab.com/mochizuki0323/DLSSNR-AMD), de mochizuki0323, que o próprio PengVIn instala.

1. No PengVIn oficial, abra **Graphics Components** e instale **Patched RADV** e **Neural rendering (DLSSNR-AMD)**. Se ele pedir a sua `nvngx_dlssnr.dll`, é ali que ela entra; a pasta do F5 não precisa dela. Ligue também um upscaler.
2. Confira se o Neural rendering do próprio PengVIn funciona no jogo. Se não funcionar, o F5 também não vai.
3. Feche tudo e rode `bash install.sh` na pasta do F5.
4. Abra **PengVIn with F5** e deixe **Neural Rendering** ligado no launcher: na AMD essa opção ainda importa. No jogo, **Insert** abre o menu do F5.

O que muda em relação à NVIDIA:

- Desde a 0.5.8, **NR Pass at** tem os três lugares. **Before** e **After Super Resolution** funcionam com o FSR e com o DLSS do PengVIn para AMD. Com o XeSS, use **Finished Picture**.
- Ele começa em **After Super Resolution**. Para ficar mais leve, diminua **Model resolution** com o **Superior Scaling** (veja [Superior Scaling](#superior-scaling)), depois use o Preset B, 1 passe, ou **Before Super Resolution**. Na log de um testador com uma RX 9060 XT (0.5.9, Preset A), o F5 levou cerca de 14,7 ms por quadro com a rede em 2560x1440 e cerca de 6,4 ms em 1696x960.
- A rede demora para ser montada na primeira vez e sempre que você muda **Model resolution** ou **Preset**. Até lá a imagem fica como está, e o menu avisa.
- O F5 agora roda uma versão própria da rede, feita a partir do código do DLSSNR-AMD. Com ela, **Memory**, **Reuse bottleneck** e a máscara de pele da rede (**Skin texture**, **Clean skin shadows**, **Skin softening**, **Tone and structure per region**) também funcionam. Os níveis com camadas int4 (rede otimizada do Preset A em Balanced, Performance ou Ultra; a do Preset B em Ultra) ainda usam o DLSSNR-AMD do PengVIn, sem essas funções. As redes otimizadas também, se o PengVIn tiver instalado uma versão do DLSSNR-AMD diferente da 0.1.1.
- Os **Preset** A e B rodam os modelos que você instalou no PengVIn. Se faltar um, roda o outro.

Ao contar como foi, diga a placa, a versão do Mesa, o FPS com o NR ligado e desligado, e se a imagem ficou certa. As linhas `F5-METER` do registro agora dizem quanto do tempo vai para cada etapa.

## Quando o PengVIn atualizar

O atualizador do PengVIn só atualiza a versão oficial e depois reabre essa, sem o F5. Feche-a e abra **PengVIn with F5** no menu de aplicativos: ele percebe a versão nova e oferece reaplicar o F5 antes de abrir. Se a versão nova não servir, ele avisa e a anterior continua funcionando. A janela precisa do `kdialog`; sem ele, rode no terminal:

```bash
~/.local/share/PengVIn-F5/f5-pengvin
```

## Usar

Abra **PengVIn with F5** no menu de aplicativos. O efeito já vem ligado: a opção **Neural Rendering** do próprio PengVIn não importa mais aqui (só na AMD). No jogo, **Insert** abre o menu do F5, e **Enable Neural Rendering** liga e desliga o efeito. O PengVIn oficial continua como estava, e os jogos salvos são os mesmos.

Desde a 0.6.1 o menu tem dois layouts, com o visual do próprio PengVIn:

- **Simple** é o que abre primeiro. Tem os ajustes do dia a dia: ligar e desligar, qualidade, estilo, força, desempenho, o HUD e o próprio menu, e mostra quanto o Neural Rendering está custando.
- **Advanced** é o menu completo, com todas as páginas e opções. O cartão vermelho **Advanced**, no topo de **Status & Presets**, abre esse menu, e o cartão **Simple**, no mesmo lugar, volta. A escolha fica guardada.

As opções citadas abaixo ficam no **Advanced**. O painel pequeno antigo e os temas continuam lá, na aba **Menu**. Com o menu aberto, o controle também funciona: direcional, A, B, e L1/R1 para trocar de aba. Ele continua abrindo com **Insert**.

O menu também pode ficar em português: ele vem em inglês, e **Menu** > **Menu language** (no Advanced, **Misc**) troca. Os termos comuns entre jogadores ficam em inglês. Este texto usa os nomes em inglês.

- **NR Pass at** escolhe onde o efeito roda. **Before Super Resolution** é o mais leve. **After** e **Finished Picture** rodam no tamanho da tela e custam bem mais.
- **Preset** escolhe a rede. O **Preset A** é o maior e mais antigo: muda mais o ambiente e a luz, e custa cerca de 70% mais tempo por passe. O **Preset B** é o novo, mais leve. **Default** roda o B.
- **Local Tone** define quanto a luz do ambiente muda, e **Local Structure**, o detalhe fino. Acima de 1, a estrutura fica mais forte no Preset A, mas no B ela enfraquece o efeito todo: nele, deixe em 1 ou menos e suba o tom.
- Ficou pesado? Use o Preset B, 1 passe, depois **Model resolution** menor com o **Superior Scaling**, depois **Before Super Resolution**.
- Ainda cintila? Aumente **Stability** (vem em 0,60), logo acima de **Pass 1**. Se coisas rápidas ficarem borradas, diminua.
- Rastro atrás do que se move? Diminua **Memory** (vem em 0,85), abaixo de **Stability**. Menos também enfraquece o efeito; 1 dá o efeito mais forte e o rastro mais longo. **Local Structure** acima de 1 alonga o rastro no Preset B.
- **Image > Override** e **Sharpness** dão nitidez ao resultado. Comece em 0,3 ou 0,4: a nitidez também traz de volta um pouco da cintilância.
- **Skin mask** encontra a pele usando a própria rede. **Skin texture** (vem em 1; 0 desliga) reforça poros, rugas e relevo só na pele. **Preview mask** mostra em branco o que conta como pele. Se **Mask in use** disser "colour", ligue **Read skin from the model**.
- **Clean skin shadows** (vem em 1; 0 desliga) tira o grão que a rede desenha na pele em sombra. Ainda granulada? Diminua **Skin texture** ou ligue **Skin softening**.
- **Tone and structure per region** dá à pele e ao resto da imagem uma força própria.
- **Reuse bottleneck** (vem ligado) roda a parte mais lenta da rede um quadro sim, um não. Desligue se o movimento rápido ficar borrado.
- **Input style** muda a imagem que a rede vê: **Watercolour**, **Smooth canvas** e **Structure hint**.
- **Compare & Debug** mostra o jogo com e sem o efeito, lado a lado ou com uma cortina, e pode congelar um quadro.
- **Image > Fake HDR**, **F5LUT** e **Magnifier** também funcionam com o Neural Rendering desligado.
- Pele com manchas? Baixe **Skin Structure** e **Local Structure** para 1.

## Superior Scaling

A melhor forma do F5 de rodar a rede em resolução menor, agora na NVIDIA e na AMD. Vem desligado.

1. Na página **NR Input**, baixe **Model resolution** para cerca de 67%.
2. Na página **NR Output**, em **Upscale Mode**, escolha **Superior Scaling**.
3. Escolha o **Temporal stabilizer**: **Light** (o padrão) ou **Strong** cintilam menos, **Off** guarda mais do detalhe fino da rede em movimento.

No Windows o estabilizador é um DLSS próprio do F5, o que não é possível aqui. Este porte tem um próprio, que não precisa de nenhuma biblioteca da NVIDIA. Não é DLSS e não fica exatamente igual à versão do Windows.

- Desde a 0.6.1 roda com vários passes (testado com 1, 2 e 3) e junto do **Compress screen edges**. Não roda com **Reuse detail**: ali roda o **Matched residual**, e o menu diz por quê.
- **Also at 100% and above** usa o estabilizador também na resolução cheia.
- Gasta um pouco de memória de vídeo: em 1440p com 67%, cerca de 80 MB a mais que o **Matched residual** com o estabilizador desligado, e cerca de 140 MB a mais com ele ligado.

## O que ainda não se sabe

- Com que velocidade roda fora da RTX 5070, e se funciona nas placas ainda não testadas. Mande as linhas `GPU:` e `Time per pass` que o instalador mostra.
- A saída em monitor HDR não foi testada.
- As últimas mudanças da 0.6.1 (os dois layouts do menu, o Superior Scaling com vários passes, o uso menor de memória e a correção da AMD) foram conferidas em bancada, ainda não num jogo.
- Jogos que fazem o upscaling numa fila de compute só funcionam com **Finished Picture**; o registro avisa.
- A máscara de pele pode pegar manchas pequenas que não são pele, como roupa clara ou madeira.
- Ainda pode ficar um rastro fraco atrás do que se move, mais ainda com 2 ou mais passes.
- **Faces only**, nos estilos de entrada, ainda acha a pele pela cor.
- Upscaler, geração de quadros e taxa de quadros são do próprio PengVIn aqui: as páginas do F5 para isso aparecem apagadas.
- Optical F5Low, o Direct DLSS SR do Superior Scaling e "Run the model before Super Resolution" não existem no Linux.

## Relatar um problema

Diga a placa, a opção usada, a resolução e o que apareceu. Se puder, mande uma captura e o registro mais novo de `~/.local/state/PengVIn/runs/`. Leia o registro antes de mandar: ele pode ter o nome do seu usuário nos caminhos.

## Remover

```bash
~/.local/share/PengVIn-F5/f5-pengvin --remove
```

## Licença

GPL-3.0. Você pode repassar esta pasta com os arquivos de licença, **sem** a DLL e sem os arquivos `data`, `data-a`, `plan` e `plan-a` que o instalador gera. O código está em `fonte/`. Créditos em `CREDITS.md`.
