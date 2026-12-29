# F5 Neural Rendering no PengVIn (Linux), versão de teste

[English](README.md)

Porte para Linux do [F5 de JanBlade](https://github.com/janblade/OptiScaler-F5-DLSSNR-Multipass) v0.1.43, ligado ao PengVIn. É um projeto da comunidade, sem relação com JanBlade, PengVIn ou NVIDIA.

## Você precisa de

- **GeForce RTX 40 ou RTX 50.** Só a RTX 5070 foi testada. As outras são experimentais: antes de instalar, o instalador roda a rede na sua placa e só continua se o resultado bater com o da 5070. RTX 20, RTX 30 e AMD não funcionam.
- PengVIn já instalado e abrindo o jogo, com o driver NVK dele e **DLSS** como upscaler. Esta versão compila no PengVIn `ea4357c8` e `8462b442`; em outra, o instalador avisa se não servir.
- Um Linux recente (glibc 2.43 ou mais nova), com `git`, `cargo`, `cc`, `glslangValidator`, `python3` e `numpy`.
- **A sua cópia da `nvngx_dlssnr.dll`, versão 310.9.16.** Ela não vem aqui porque é da NVIDIA e não pode ser repassada. O instalador confere a versão.

## Instalar

1. Baixe o ZIP em [Releases](https://github.com/cmasterzin-art/F5-NeuralRender-PengVIn/releases), extraia e coloque a `nvngx_dlssnr.dll` na pasta.
2. Feche o jogo e o launcher, abra um terminal nesta pasta e rode:

```bash
bash install.sh
```

O instalador está em inglês. Ele gera a rede a partir da DLL, testa a rede na placa e compila o PengVIn com o F5. A compilação leva alguns minutos, e mais na primeira vez. Depois disso esta pasta pode ser apagada.

Já tem uma versão anterior do mod? Faça o mesmo com o ZIP novo. Suas opções ficam, e a DLL não é pedida de novo.

## Quando o PengVIn atualizar

O atualizador do PengVIn só atualiza a versão oficial e depois reabre essa, sem o F5. Feche-a e abra **PengVIn with F5** no menu de aplicativos: ele percebe a versão nova e oferece reaplicar o F5 antes de abrir. Se a versão nova não servir, ele avisa e a anterior continua funcionando. A janela precisa do `kdialog`; sem ele, rode no terminal:

```bash
~/.local/share/PengVIn-F5/f5-pengvin
```

## Usar

Abra **PengVIn with F5** no menu de aplicativos. O efeito já vem ligado: a opção **Neural Rendering** do próprio PengVIn não importa mais aqui. No jogo, **Insert** abre o menu do F5, e **Enable Neural Rendering** liga e desliga o efeito. O PengVIn oficial continua como estava, e os jogos salvos são os mesmos.

- **NR Pass at** escolhe onde o efeito roda. **Before Super Resolution** é o mais leve. **After** e **Finished Picture** rodam no tamanho da tela e custam bem mais.
- Ficou pesado? Use 1 passe, depois **Before Super Resolution**, depois **Model resolution** menor.
- Ainda cintila? Aumente **Stability** (vem em 0,60), logo acima de **Pass 1**. Se coisas rápidas ficarem borradas, diminua.
- **Image > Override** e **Sharpness** dão nitidez ao resultado. Comece em 0,3 ou 0,4: a nitidez também traz de volta um pouco da cintilância.
- **Skin mask** encontra a pele usando a própria rede. **Skin texture** (vem em 1; 0 desliga) reforça poros, rugas e relevo só na pele. **Preview mask** mostra em branco o que conta como pele. Se **Mask in use** disser "colour", ligue **Read skin from the model**.
- Pele parecendo suja ou granulada? Diminua **Skin texture**.
- Pele com manchas? Baixe **Skin Structure** e **Local Structure** para 1.

## O que ainda não se sabe

- Se funciona e com que velocidade em qualquer placa que não seja a RTX 5070. Mande as linhas `GPU:` e `Time per pass` que o instalador mostra.
- A saída em monitor HDR não foi testada.
- A máscara de pele pode pegar manchas pequenas que não são pele, como roupa clara ou madeira.
- Com 2 ou mais passes, ainda pode ficar um rastro fraco atrás do que se move.
- **Faces only**, nos estilos de entrada, ainda acha a pele pela cor. **Tone and structure per region** e **Skin softening** não existem no Linux.
- **Fake HDR**, na aba Image, ainda não faz nada no Linux.
- Optical F5Low, Superior Scaling com DLSS privado e "Run the model before Super Resolution" não existem no Linux.

## Relatar um problema

Diga a placa, a opção usada, a resolução e o que apareceu. Se puder, mande uma captura e o registro mais novo de `~/.local/state/PengVIn/runs/`. Leia o registro antes de mandar: ele pode ter o nome do seu usuário nos caminhos.

## Remover

```bash
~/.local/share/PengVIn-F5/f5-pengvin --remove
```

## Licença

GPL-3.0. Você pode repassar esta pasta com os arquivos de licença, **sem** a DLL e sem os arquivos `data` e `plan` que o instalador gera. O código está em `fonte/`. Créditos em `CREDITS.md`.
