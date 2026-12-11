[![No catálogo do RemadeByAI](https://remadebyai.com/assets/badge/listed-dark.svg)](https://remadebyai.com/apps/fluidwin/)

<details>
<summary>Escolher idioma</summary>

[English](../README.md) · [Italiano](README.it.md) · [Español](README.es.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · **Português (Brasil)** · [العربية](README.ar.md) · [Türkçe](README.tr.md)

</details>

# FluidWin

**Windows 11, agora mais fluido.**

O FluidWin é uma camada gratuita e de código aberto para a área de trabalho que reinventa a maneira de abrir aplicativos, gerenciar janelas e interagir com o Windows 11. Ao fechar o FluidWin, sua barra de tarefas original volta.

**[↓ Baixar para Windows 11](https://github.com/clooudfn/FluidWin/releases/latest)**

Portátil · Sem privilégios de administrador · Sem alterações nos arquivos de sistema do Windows

[Como experimentar](#como-experimentar) · [Como fechar](#como-fechar) · [Novidades da versão 1.6.0](#novidades-da-versão-160)

<p align="center">
  <img src="gif/genio.gif" width="560" alt="Uma janela sendo minimizada no dock e saindo dele novamente">
</p>

**Feito por uma só pessoa, por amor ao projeto.** Eu queria que o Windows fosse mais suave, mais vivo e mais agradável de usar. Então comecei a redesenhá-lo, uma parte por vez.

## O que ele faz

### O dock

O dock ocupa o lugar da barra de tarefas. Ele mostra seus aplicativos e exibe um pequeno número no ícone quando há novas
notificações. Na ponta, ficam a pilha de **Downloads** (clique nela para ver seus arquivos mais recentes) e a **Lixeira**,
para onde você pode arrastar arquivos que quer excluir.

Passe o mouse sobre um aplicativo para ver **prévias ao vivo** de suas janelas surgindo atrás do ícone. Clique com o botão
direito para acessar os **comandos** do aplicativo (nova janela, arquivos recentes e assim por diante, os mesmos exibidos
pelo Windows), arraste os ícones para **reordená-los** e oculte os aplicativos que não quer ver. O dock pode ficar nas bordas
**inferior, superior, esquerda ou direita** da tela (segure **Alt** e arraste-o para outra borda). Ele também tem botões
para mostrar a área de trabalho e trazer as janelas de volta.

Se você usa mais de uma tela, leve o mouse à borda da outra tela para mover o dock para lá.

### O notch

No topo da tela, há um pequeno notch que mostra as horas. Quando algo acontece, ele se expande para mostrar o volume
quando você o altera, as notificações à medida que chegam, a música em reprodução com seus controles e um temporizador.

<table>
  <tr>
    <td><img src="gif/notch-volume.gif" width="400" alt="Volume no notch"></td>
    <td><img src="gif/notch-notifica.gif" width="400" alt="Uma notificação no notch"></td>
  </tr>
  <tr>
    <td><img src="gif/notch-musica.gif" width="400" alt="Música no notch"></td>
    <td><img src="gif/notch-timer.gif" width="400" alt="Um temporizador no notch"></td>
  </tr>
</table>

Ele também tem uma **prateleira**: arraste arquivos para o notch para deixá-los ali temporariamente e depois arraste-os
para onde precisar. Um pontinho acende quando um aplicativo está usando o microfone ou a câmera, e um aviso breve aparece
ao conectar fones de ouvido ou quando a bateria está acabando. Clique na música em reprodução para abrir o aplicativo
que está tocando. Se preferir uma tela mais limpa, o notch pode ficar oculto até ter algo para mostrar.

### A central de controle

O último ícone do dock abre a central de controle. Tudo abre no mesmo painel de vidro: Wi-Fi, Bluetooth, tema escuro,
opção de manter o computador ativo, modo silencioso (também por um tempo definido), temporizador, microfone, notificações,
calendário, previsão do tempo e notícias (você escolhe a cidade, a fonte de notícias e a unidade, °C ou °F). Você pode
selecionar uma **rede Wi-Fi** ali mesmo. O calendário segue o do Windows, mesmo que não seja o gregoriano. Em notebooks,
a central também mostra a bateria e a autonomia restante.

<p align="center">
  <img src="gif/centro.gif" width="320" alt="A central de controle abrindo a partir do dock">
  &nbsp;&nbsp;
  <img src="gif/mixer.gif" width="320" alt="O mixer de volume na central de controle">
</p>

Dali você também abre o **mixer de volume**, que mostra o volume de cada saída de áudio e, logo abaixo, um controle
separado para cada aplicativo que está reproduzindo som. Ao lado, fica o **histórico da área de transferência**, com
os últimos itens que você copiou.

### Janelas em movimento

As janelas **se minimizam no dock** com um efeito de gênio e voltam a sair dele. Elas **abrem e fecham** com um leve
salto e, ao serem arrastadas, balançam como gelatina sem que o conteúdo pare de se atualizar.

<p align="center">
  <img src="gif/gelatina.gif" width="640" alt="Uma janela balançando enquanto é arrastada">
</p>

### O menu do botão direito

Na área de trabalho e no Explorador de Arquivos, o menu do botão direito reúne tudo em um só lugar. Nada de “Mostrar mais
opções”. Ele tem os mesmos itens do menu do Windows, com ícones pequenos, acesso rápido a **Executar como administrador**
e uma seta na parte de baixo que revela os outros itens ao passar o mouse sobre ela.

<p align="center">
  <img src="gif/menu-destro.gif" width="560" alt="O menu do botão direito no Explorador de Arquivos">
</p>

### Busca e visão geral

**Win+Tab** abre a busca por aplicativos, arquivos e pastas (por meio do índice de pesquisa do Windows), configurações
e cálculos rápidos, enquanto uma onda de cor ilumina as bordas da tela. **Alt+Tab** abre uma visão geral de todas as
janelas abertas, do mesmo jeito que no Windows: segure Alt, pressione Tab para navegar e solte Alt para trocar de janela.

<p align="center">
  <img src="gif/ricerca.gif" width="640" alt="A busca com as bordas coloridas">
</p>

### Encaixe de janelas

Arraste uma janela até a borda superior da tela para maximizá-la, até a borda esquerda ou direita para ocupar metade da
tela ou até um canto para ocupar um quarto. Uma prévia de vidro mostra onde a janela vai ficar, e ela desliza até o
lugar. **Win+←** e **Win+→** fazem o mesmo pelo teclado. Passe o mouse sobre o botão de maximizar (ou pressione
**Win+Z**) para escolher um layout: duas metades, dois terços e um terço, três colunas ou quatro quadrantes. Arraste uma
janela maximizada pela barra de título para tirá-la do lugar ou dê dois cliques na barra de título para restaurá-la.
O encaixe do FluidWin substitui o do Windows apenas enquanto o FluidWin está aberto (você pode voltar ao modo do Windows
em **Animações**, nas configurações). O FluidWin não encaixa aplicativos executados como administrador.

### Cursores personalizados

Arraste um pacote de cursores (um arquivo `.zip`, `.rar` ou `.7z`, como os que você encontra no DeviantArt) para a
seção **Cursor** das configurações. O FluidWin identifica a função de cada cursor e usa o pacote enquanto estiver
aberto. Ao fechar o FluidWin, os cursores do Windows voltam. Isso também funciona em versões do Windows em que as
configurações do sistema não aplicam cursores personalizados.

### Configurações

Você pode ativar ou desativar cada recurso nas configurações, organizadas em seções simples. Também pode escolher o
idioma (são oito), o formato dos cantos, a aparência do vidro do dock e um dos papéis de parede do próprio FluidWin.

<p align="center">
  <img src="gif/impostazioni.gif" width="560" alt="A janela de configurações">
</p>

...e muito mais.

## Novidades da versão 1.6.0

A versão traz principalmente correções e refinamentos, além de uma biblioteca de jogos e novos visuais para menus e prévias.

- **Biblioteca de jogos** (PR #25, de @CJKaufman): a seção Jogos encontra seus jogos da Steam, Epic, GOG, Xbox,
  EA app, Ubisoft e Battle.net e mostra as capas de cada um. O botão no dock é desativado por padrão. Para ativá-lo, vá
  a Configurações > **Jogos**.
- **Melhor detecção de jogos em tela cheia** (da PR #34, de @CJKaufman): o FluidWin reconhece janelas do Unreal,
  Unity, Source e de outras engines, além dos jogos da sua biblioteca, para que o dock não fique no caminho.
- **O notch sai do caminho** (#57): quando a janela de um aplicativo fica embaixo dele, o notch se reduz a uma linha
  fina para deixar as abas do navegador visíveis e acessíveis. Deixe o mouse na borda superior da tela para abri-lo.
- **Menus e prévias em vidro líquido:** novos estilos para os menus do botão direito (Droplet, Capsules, Island) e
  para as prévias das janelas no dock (Pedestal, Fan, List), em Configurações > Geral.
- **Relógio de 12 horas** (#60).
- **Feche aplicativos em segundo plano** pela central de controle: use Fechar primeiro e, se o aplicativo não
  responder, use Forçar encerramento.
- **Correções:** aplicativos que mudam de pasta após uma atualização podem ser adicionados ao dock novamente (#61);
  textos em alfabeto latino não ficam mais invertidos em árabe; arrastar um arquivo para fora da pilha de Downloads não
  trava mais o FluidWin; reutilizar um item do histórico da área de transferência não faz mais uma cópia duplicada;
  as janelas de vidro são redesenhadas após a reinicialização do driver gráfico. Há ainda várias pequenas correções
  feitas em uma revisão minuciosa do código.
- **Turco:** ajustes em dois textos da interface e atualização do README em turco (PR #52, de @bugycugy).

## Atalhos de teclado

| Teclas | O que fazem |
|---|---|
| Alt+Tab | Mostra uma visão geral das janelas abertas |
| Win+Tab | Abre a busca |
| Ctrl+Win+T | Ativa ou desativa a opção de manter a janela ativa sempre no topo |
| Win+←/→ | Encaixa a janela ativa em uma metade da tela |
| Win+Z | Permite escolher um layout para a janela ativa |
| Ctrl+Alt+Shift+F12 | Saída de emergência: encerra o FluidWin e restaura o Windows, mesmo se o FluidWin não estiver respondendo |

## Como experimentar

1. Acesse a **[versão mais recente](https://github.com/clooudfn/FluidWin/releases/latest)** e baixe o arquivo `FluidWin-x.y.z.zip` na seção **Assets**.
2. Extraia o conteúdo em qualquer pasta e abra `FluidWin.exe`.

Pronto. Não é preciso instalar nem baixar mais nada.

> O Windows pode exibir a mensagem “O Windows protegeu o computador”. Isso pode acontecer com aplicativos novos e
> sem assinatura digital. Clique em **Mais informações** e depois em **Executar assim mesmo**.

Você precisa do **Windows 11**.

## Como fechar

Use qualquer uma destas opções para sair do FluidWin:

- clique com o botão direito em um espaço vazio do dock e escolha **Sair do FluidWin**;
- vá a **Configurações**, **Geral**, **Sair do FluidWin**;
- abra a **central de controle** (o último ícone à direita do dock) e selecione **Em segundo plano**, **FluidWin**, **Sair**;
- pressione **Ctrl+Alt+Shift+F12** para usar a saída de emergência. Um pequeno processo separado do FluidWin cuida dela,
  por isso o atalho funciona mesmo se o programa travar: se o FluidWin não responder, ele é encerrado à força e o
  Windows é restaurado.

Quando o FluidWin fecha (inclusive se travar ou se você encerrá-lo pelo Gerenciador de Tarefas), o Windows volta a
funcionar como antes: a barra de tarefas reaparece, as janelas voltam a ficar visíveis e opacas, as animações, o encaixe,
os cursores e a função “sempre no topo” do Windows são restaurados, e o espaço reservado para o dock é liberado.
O FluidWin nunca modifica arquivos de sistema do Windows.

Há uma exceção: se você ativou as **notificações do FluidWin**, os banners de notificação do Windows continuam
desativados até que você desative essa opção, pois o Windows só lê essa configuração quando você entra na sua conta.

Você também pode ligar ou desligar cada recurso nas configurações. Para remover o FluidWin por completo, feche-o e
exclua a pasta dele.

## Atualizações

Quando uma nova versão é publicada aqui, o FluidWin avisa na próxima vez que você o abre, com um pequeno cartão no
canto superior direito. Ao clicar em **Baixar**, ele baixa a nova versão desta página, verifica se o arquivo é exatamente
o que foi publicado, substitui a versão em uso e reinicia. Nada acontece sem que você clique. Para desativar a
verificação, vá a **Geral**, nas configurações, e desative **Verificar atualizações**.

## Como o FluidWin é feito

O FluidWin é um projeto desenvolvido com auxílio de IA, usando o Claude Code.

Não escrevo cada linha de código por conta própria. Meu papel é definir a visão do projeto, projetar a experiência,
tomar decisões de arquitetura, estabelecer limites para o desenvolvimento, revisar a implementação, testar os
resultados e orientar cada etapa até que o programa funcione como planejado.

A IA é a ferramenta de implementação, não a dona do projeto.

Um dos meus principais objetivos é manter o FluidWin o menos invasivo possível: ele funciona por cima do Windows, em
vez de tentar substituir ou alterar profundamente o sistema operacional.

Acredito que o desenvolvimento com auxílio de IA pode gerar software que vale a pena usar, desde que haja uma direção
clara, supervisão cuidadosa, testes e responsabilidade pessoal.

O código-fonte é público. Qualquer pessoa pode examinar como o FluidWin funciona e avaliar o resultado por conta própria.

## Bom saber

- Esta ainda é uma **versão inicial**. Testei com cuidado no meu PC, mas não em todos os PCs do mundo. Se algo não
  funcionar, me avise em [Issues](https://github.com/clooudfn/FluidWin/issues). Nas configurações, vá a **Geral**, **Diagnóstico**, **Copiar** para
  obter um relatório curto (sem dados pessoais) e colá-lo lá.
- A interface está disponível em **italiano, inglês, espanhol, francês, alemão, português, árabe e turco** (você pode
  trocar o idioma nas configurações). As traduções além do italiano e do inglês são novas. Se algo soar estranho, me avise.
- O programa não pede privilégios de administrador, não altera arquivos do Windows e não injeta código em outros aplicativos.
- Ele só se conecta à internet para a previsão do tempo e a busca de cidades ([Open-Meteo](https://open-meteo.com)), as
  notícias (feeds públicos de ANSA, BBC News, The Guardian ou Al Jazeera) e, ao iniciar, para verificar no GitHub se há uma
  nova versão. Nenhum dado pessoal é enviado.

## Para quem quer ver o código

Está tudo aqui, em C++. Para compilar, instale o [MSYS2](https://www.msys2.org) com `mingw-w64-ucrt-x86_64-gcc` e
execute `compila.ps1`.

## Traduções

Obrigado a quem ajudou a traduzir o FluidWin: turco por @bugycugy e árabe por @ahmdmusa.

## Licença

[MIT](../LICENSE): você pode usar, modificar e compartilhar o projeto livremente. (c) 2026 Clooudy.

O FluidWin é um projeto independente, sem vínculo com a Microsoft.
