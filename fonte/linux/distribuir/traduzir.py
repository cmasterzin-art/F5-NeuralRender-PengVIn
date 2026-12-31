#!/usr/bin/env python3
"""traduzir.py <f5-pengvin> <saída>: the English copy of the profile installer. Stops if a Portuguese message is left."""
import re, sys
T = [l.split(' => ') for l in r'''
# Instala o F5 original (porte para Linux) como um perfil ao lado do PengVIn. => # Installs the original F5 (Linux port) as a profile next to PengVIn.
# O PengVIn oficial nunca é alterado: o perfil tem executável, mods e configurações próprios. => # The official PengVIn is never changed: the profile has its own executable, mods and settings.
  # Todos os núcleos. As partes grandes do PengVIn pedem até 8 GB juntas e as outras uns 0,5 GB cada: com pouca memória livre, menos de cada vez. =>   # Every core. PengVIn's large parts take up to 8 GB together and the others some 0.5 GB each: with little free memory, fewer at a time.
# o que é do usuário: config.toml e mods => # the user's own: config.toml and mods
# o que é gerado: executável, F5 e modelo => # generated: executable, F5 and model
# OptiScaler.ini, perfis, temas, traduções e LUTs do F5 => # F5's OptiScaler.ini, presets, themes, translations and LUTs
    --forcar) forcar=true ;; =>     --force|--forcar) forcar=true ;;
    --conferir) acao=conferir ;; =>     --check|--conferir) acao=conferir ;;
    --remover) acao=remover ;; =>     --remove|--remover) acao=remover ;;
    --estado) acao=estado ;; =>     --status|--estado) acao=estado ;;
    --abrir) acao=abrir ;; =>     --open|--abrir) acao=abrir ;;
f5-pengvin --abrir      abre o perfil; se o PengVIn mudou de versão, oferece reaplicar o F5 antes => f5-pengvin --open       open the profile; if PengVIn changed version, offer to reapply F5 first
f5-pengvin              instala ou atualiza o perfil PengVIn com F5 => f5-pengvin              install or update the PengVIn with F5 profile
f5-pengvin --forcar     recompila mesmo se já estiver instalado => f5-pengvin --force      build again even if already installed
f5-pengvin --conferir   aplica o patch e compila, sem instalar => f5-pengvin --check      patch and build without installing
f5-pengvin --remover    apaga o perfil; o PengVIn oficial e suas opções ficam => f5-pengvin --remove     delete the profile; the official PengVIn and your settings stay
f5-pengvin --estado     mostra o que está instalado => f5-pengvin --status     show what is installed
--gui usa janelas em vez do terminal => --gui uses windows instead of the terminal
Registro em %s => Log: %s
"Registro: $log" => "Log: $log"
# O atalho passa por aqui: depois de uma atualização do PengVIn, o F5 é reaplicado antes de abrir. => # The app menu entry goes through here: after a PengVIn update, F5 is reapplied before opening.
O F5 instalado não é o desta versão do PengVIn ($versao). Rode f5-pengvin para reaplicar. => The installed F5 is not for this PengVIn version ($versao). Run f5-pengvin to reapply it.
O PengVIn foi atualizado. Rode f5-pengvin no terminal para reaplicar o F5. => PengVIn was updated. Run f5-pengvin in a terminal to reapply F5.
'Reaplicar agora' => 'Reapply now'
'Abrir a versão anterior' => 'Open the previous version'
'Cancelar' => 'Cancel'
# Na AMD ($F/amd, criado pelo install.sh) a rede é a do DLSSNR-AMD, que o próprio PengVIn instala. => # On AMD ($F/amd, made by install.sh) the network is DLSSNR-AMD's, which PengVIn installs itself.
# O menu do KDE pode guardar o comando anterior do atalho, que não passa pela conferência de versão. => # KDE's menu may hold the shortcut's previous command, which skips the version check.
O PengVIn ou o F5 foi atualizado, e o F5 precisa ser reaplicado. => PengVIn or F5 was updated, so F5 has to be reapplied.
Leva alguns minutos. Suas opções e seus mods ficam como estão. => This takes a few minutes. Your settings and mods stay as they are.
O PengVIn com F5 não está instalado. Instalar agora? => PengVIn with F5 is not installed. Install it now?
Leva alguns minutos. => This takes a few minutes.
# se falhar, o erro já foi mostrado e o perfil anterior abre => # on failure the error was already shown, and the previous profile opens
O perfil com F5 não está instalado. => The F5 profile is not installed.
Interrompido. A instalação do PengVIn não foi alterada. => Interrupted. The PengVIn installation was not changed.
O PengVIn não está instalado em $P. => PengVIn is not installed in $P.
O código-fonte desta versão do PengVIn não foi encontrado. Atualize o PengVIn pelo launcher e tente de novo. => The source code of this PengVIn version was not found. Update PengVIn from its launcher and try again.
A pasta $versao e o código-fonte ${rev:0:12} são de versões diferentes. Atualize o PengVIn e tente de novo. => The folder $versao and the source code ${rev:0:12} are different versions. Update PengVIn and try again.
PengVIn oficial: %s => Official PengVIn: %s
Perfil com F5: instalado, feito para %s => F5 profile: installed, built for %s
Perfil com F5: não instalado => F5 profile: not installed
# A mesma trava do atualizador do PengVIn: os dois nunca compilam ou instalam juntos. => # The same lock as PengVIn's updater: the two never build or install at the same time.
O PengVIn está sendo atualizado. Espere terminar e clique de novo. => PengVIn is being updated. Wait for it to finish and try again.
O perfil com F5 já está em dia ($versao). Use --forcar para recompilar. => The F5 profile is already up to date ($versao). Use --force to build it again.
O perfil com F5 já está em dia ($versao). => The F5 profile is already up to date ($versao).
Recompilar mesmo assim? => Build it again anyway?
Preparando… => Preparing...
# Um patch que não serve sai inteiro, sem levar os outros junto. => # A patch that does not fit is taken out whole, without affecting the others.
# arquivo, passo, nome => # file, step, name
Não foi possível desfazer um patch que não serve nesta versão. => Could not undo a patch that does not fit this version.
Sem %s nesta versão. => Without %s in this version.
# $1 = com|sem o patch => # $1 = com|sem (with|without) the patch
Preparando o código do PengVIn => Preparing the PengVIn source
Não foi possível copiar o código do PengVIn. => Could not copy the PengVIn source.
Aplicando o F5 => Applying F5
# A mesclagem de três vias precisa dos arquivos originais em que o patch foi feito. => # The three-way merge needs the original files the patch was made on.
# O patch da versão mais nova e, se não servir, os das anteriores (patch/<versão>/). => # The patch for the newest version and, if it does not fit, those for the earlier ones (patch/<version>/).
Não foi possível preparar o patch. => Could not prepare the patch.
Esta versão do PengVIn mudou trechos que o F5 altera, e o patch precisa ser adaptado. O PengVIn oficial e o perfil instalado continuam como estavam. => This PengVIn version changed code that F5 modifies, so the patch has to be adapted. The official PengVIn and any installed profile are unchanged.
'Aplicando as melhorias de CPU' 'as melhorias de CPU' => 'Applying the CPU improvements' 'the CPU improvements'
# Sem commit: o PengVIn confere que o executável e o código têm a mesma revisão. => # No commit: PengVIn checks that the executable and the source are the same revision.
Falta o programa $cmd, necessário para compilar o PengVIn. => The program $cmd is missing; it is needed to build PengVIn.
# As mesmas opções que o instalador oficial usa nesta versão. => # The same options the official installer uses for this version.
Compilando o PengVIn com o F5 (alguns minutos) => Building PengVIn with F5 (a few minutes)
A compilação falhou. O PengVIn oficial e o perfil instalado continuam como estavam. => The build failed. The official PengVIn and any installed profile are unchanged.
O executável novo não abre. O PengVIn oficial e o perfil instalado continuam como estavam. => The new executable does not start. The official PengVIn and any installed profile are unchanged.
O jogo está aberto. Feche-o e tente de novo. => The game is running. Close it and try again.
O launcher do perfil com F5 está aberto. Feche-o e tente de novo. => The launcher of the F5 profile is open. Close it and try again.
# Só o que este instalador gerou. perfil/ e as opções do F5 ficam para uma nova instalação. => # Only what this installer generated. perfil/ and the F5 settings stay for a new installation.
Perfil com F5 removido. O PengVIn oficial não foi alterado. Suas opções continuam em $Q e $D. => F5 profile removed. The official PengVIn was not changed. Your settings are still in $Q and $D.
Conferindo os arquivos do F5 => Checking the F5 files
Os arquivos do F5 em $F/f5 estão danificados. => The F5 files in $F/f5 are damaged.
A biblioteca do F5 não carrega neste sistema. => The F5 library does not load on this system.
# O PengVIn só liga o F5 se achar todos os arquivos da rede que ele lista. => # PengVIn only turns F5 on if it finds every network file it lists.
O patch do F5 não lista os arquivos da rede. => The F5 patch does not list the network files.
O PengVIn espera o arquivo da rede $arquivo, que não está no pacote do F5. => PengVIn expects the network file $arquivo, which is not in the F5 package.
O executável compilado não contém o F5. => The built executable does not contain F5.
"Esta versão do PengVIn ainda não aceita: $(printf '%s; ' "${faltou[@]}")o resto funciona normalmente." => "This PengVIn version does not accept: $(printf '%s; ' "${faltou[@]}")the rest works normally."
O F5 é compatível com esta versão do PengVIn ($versao). Nada foi instalado. => F5 is compatible with this PengVIn version ($versao). Nothing was installed.
O jogo está aberto. Feche-o e clique de novo: a compilação já está pronta e será rápida. => The game is running. Close it and run this again: the build is done, so it will be quick.
O launcher do perfil com F5 está aberto. Feche-o e clique de novo: a compilação já está pronta e será rápida. => The launcher of the F5 profile is open. Close it and run this again: the build is done, so it will be quick.
Montando o perfil => Assembling the profile
Não foi possível montar o perfil. => Could not assemble the profile.
# Conta também a rede desta placa: trocar de placa ou refazer os arquivos dela pede instalar de novo. => # Counts this card's network too: changing cards or remaking its files asks for a new install.
# --update=none só existe no cp mais novo; -n é o mesmo pedido no antigo. => # Only newer versions of cp have --update=none; -n asks the same of the older ones.
# Temas, traduções e LUTs do F5; os que o usuário mudou ficam. => # F5's themes, translations and LUTs; the ones the user changed stay.
# As opções e os mods começam como cópia dos atuais e depois seguem independentes. => # Settings and mods start as a copy of the current ones and are independent from then on.
Não foi possível preparar as opções do perfil. => Could not prepare the profile settings.
Não foi possível colocar o mod do F5. => Could not put the F5 mod in place.
A conferência final falhou. => The final check failed.
Instalando o perfil => Installing the profile
Não foi possível guardar o perfil anterior. => Could not set the previous profile aside.
Não foi possível instalar o perfil. O anterior foi mantido. => Could not install the profile. The previous one was kept.
Name=PengVIn com F5 => Name=PengVIn with F5
Comment=PengVIn com o F5 Neural Rendering de JanBlade; Insert abre o menu no jogo => Comment=PengVIn with JanBlade's F5 Neural Rendering; Insert opens the menu in game
Perfil \"PengVIn com F5\" instalado para ${rev:0:12}. Abra-o pelo menu de aplicativos; no jogo, Insert abre o menu do F5. O PengVIn oficial não foi alterado. => Profile \"PengVIn with F5\" installed for ${rev:0:12}. Open it from your app menu; in game, Insert opens the F5 menu. The official PengVIn was not changed.
'''.strip('\n').split('\n')]
s = open(sys.argv[1]).read()
for a, b in T:
    if a not in s: sys.exit(f'traduzir.py: not found: {a}')
    s = s.replace(a, b)
left = [l for l in s.split('\n') if re.search(r"[À-ÿ…]|\b(foi|para o|você|arquivo da|está|perfil com|Feche|Falta)\b", l)]
if left: sys.exit('traduzir.py: still in Portuguese:\n' + '\n'.join(left))
open(sys.argv[2], 'w').write(s)
