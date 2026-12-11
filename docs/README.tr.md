[![RemadeByAI'da listeleniyor](https://remadebyai.com/assets/badge/listed-dark.svg)](https://remadebyai.com/apps/fluidwin/)

<details>
<summary>Dil seçin</summary>

[English](../README.md) · [Italiano](README.it.md) · [Español](README.es.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · [Português (Brasil)](README.pt-BR.md) · [العربية](README.ar.md) · **Türkçe**

</details>

# FluidWin

**Daha akıcı bir Windows 11.**

FluidWin; uygulamaları başlatma, pencereleri yönetme ve Windows 11'i kullanma biçiminizi yeniden şekillendiren ücretsiz, açık kaynaklı bir masaüstü katmanıdır. FluidWin'den çıktığınızda Windows'un kendi görev çubuğu geri gelir.

**[↓ Windows 11 için indir](https://github.com/clooudfn/FluidWin/releases/latest)**

Taşınabilir · Yönetici izni gerekmez · Windows sistem dosyalarını değiştirmez

[Nasıl denenir?](#nasıl-denenir) · [Nasıl kapatılır?](#nasıl-kapatılır) · [1.6.0'daki yenilikler](#160daki-yenilikler)

<p align="center">
  <img src="gif/genio.gif" width="560" alt="Dock'a küçülen ve oradan geri çıkan bir pencere">
</p>

**Tek kişinin, sevgisiyle yaptığı bir proje.** Windows'un daha yumuşak, daha canlı ve kullanması daha keyifli olmasını istedim. Ben de onu parça parça yeniden tasarlamaya başladım.

## Neler yapıyor?

### Dock

Dock, görev çubuğunun yerini alır. Uygulamalarınızı gösterir; bir uygulamanın yeni bildirimi varsa simgesinde küçük bir sayı belirir. Sonda bir **İndirilenler** yığını (son dosyalarınızı görmek için tıklayın) ve dosyaları silmek için üzerine sürükleyebileceğiniz **Geri Dönüşüm Kutusu** bulunur.

Fareyi bir uygulamanın üzerinde tutun: pencerelerinin **canlı önizlemeleri** simgenin arkasından yükselir. Bir uygulamaya sağ tıklayarak **komutlarına** ulaşın (yeni pencere, son dosyalar vb.; Windows'un gösterdiklerinin aynısı), simgeleri sürükleyerek **yeniden sıralayın** ve görmek istemediğiniz uygulamaları gizleyin. Dock ekranın **altında, üstünde, solunda veya sağında** durabilir (**Alt** tuşunu basılı tutup başka bir kenara sürükleyin). Masaüstünü göstermek ve pencerelerinizi geri getirmek için düğmeleri de vardır.

Birden fazla ekran kullanıyorsanız fareyi diğer ekranın kenarına götürün; dock oraya taşınır.

### Çentik

Ekranın üstünde saati gösteren küçük bir çentik vardır. Bir şey olduğunda genişler ve onu gösterir: değiştirirken ses düzeyini, geldikçe bildirimleri, çalan parçayı ve denetimlerini ya da zamanlayıcıyı.

<table>
  <tr>
    <td><img src="gif/notch-volume.gif" width="400" alt="Çentikte ses düzeyi"></td>
    <td><img src="gif/notch-notifica.gif" width="400" alt="Çentikte bir bildirim"></td>
  </tr>
  <tr>
    <td><img src="gif/notch-musica.gif" width="400" alt="Çentikte müzik"></td>
    <td><img src="gif/notch-timer.gif" width="400" alt="Çentikte bir zamanlayıcı"></td>
  </tr>
</table>

Bir de **rafı** vardır: dosyaları geçici olarak koymak için çentiğe sürükleyip bırakın, sonra ihtiyaç duyduğunuz yere sürükleyin. Bir uygulama mikrofonu veya kamerayı kullanırken küçük bir nokta yanar. Kulaklık bağladığınızda veya pil azaldığında kısa bir bildirim görünür. Çalan parçaya tıklarsanız onu çalan uygulamaya geçersiniz. Sade bir ekran tercih ederseniz çentik, gösterecek bir şeyi olana kadar gizli kalabilir.

### Denetim merkezi

Dock'un son simgesi denetim merkezini açar. Her şey aynı cam panel içinde açılır: Wi-Fi, Bluetooth, koyu tema, uyanık tutma, sessiz mod (belirli bir süre için de ayarlanabilir), zamanlayıcı, mikrofon, bildirimler, takvim, hava durumu ve haberler (şehri, haber kaynağını ve °C veya °F birimini siz seçersiniz). Bir **Wi-Fi ağına** doğrudan buradan bağlanabilirsiniz. Takvim, Miladi olmasa bile Windows'ta seçili takvimi izler. Dizüstü bilgisayarlarda pil durumunu ve kalan süreyi de gösterir.

<p align="center">
  <img src="gif/centro.gif" width="320" alt="Denetim merkezinin dock'tan açılması">
  &nbsp;&nbsp;
  <img src="gif/mixer.gif" width="320" alt="Denetim merkezindeki ses karıştırıcısı">
</p>

Buradan **ses karıştırıcısını** da açabilirsiniz: her ses çıkışının düzeyi ve altında, ses çalan her uygulama için ayrı bir ses düzeyi bulunur. Yanında, en son kopyaladıklarınızı gösteren **pano geçmişi** vardır.

### Hareketli pencereler

Pencereler Genie efektiyle **dock'a küçülür** ve oradan geri çıkar. Hafifçe sekerek **açılıp kapanır**; sürüklerken de içerikleri canlı kalır ve jöle gibi hafifçe sallanırlar.

<p align="center">
  <img src="gif/gelatina.gif" width="640" alt="Sürüklenirken sallanan bir pencere">
</p>

### Sağ tık menüsü

Masaüstünde ve Dosya Gezgini'nde sağ tık menüsü her şeyi tek bir yerde toplar: artık “Daha fazla seçenek göster”e gerek yok. Windows menüsündeki öğeleri küçük simgelerle, hızlı erişilen bir **Yönetici olarak çalıştır** komutuyla ve fareyi üzerine getirince kalan seçenekleri gösteren bir okla sunar.

<p align="center">
  <img src="gif/menu-destro.gif" width="560" alt="Dosya Gezgini'ndeki sağ tık menüsü">
</p>

### Arama ve genel görünüm

**Win+Tab**, ekran kenarlarını bir renk dalgasıyla aydınlatırken aramayı açar: uygulamalar, dosyalar ve klasörler (Windows arama dizininden), ayarlar ve hızlı hesaplamalar. **Alt+Tab**, açık pencerelerinizin genel görünümünü açar. Windows'taki gibi kullanılır: Alt tuşunu basılı tutun, Tab ile ilerleyin ve geçiş yapmak için Alt'ı bırakın.

<p align="center">
  <img src="gif/ricerca.gif" width="640" alt="Renkli ekran kenarlarıyla arama">
</p>

### Pencere yerleştirme

Bir pencereyi büyütmek için ekranın üst kenarına, ekranın yarısını kaplaması için sol veya sağ kenara, dörtte birini kaplaması için köşeye sürükleyin. Cam önizleme pencerenin nereye gideceğini gösterir; pencere kayarak yerine oturur. Klavyeden **Win+Sol** ve **Win+Sağ** aynı işi yapar. Düzen seçmek için fareyi büyütme düğmesinin üzerinde bekletin veya **Win+Z** tuşlarına basın: iki yarım, üçte iki ve üçte bir, üç sütun veya dört çeyrek. Büyütülmüş pencereyi yerinden almak için başlık çubuğundan sürükleyin ya da eski boyutuna döndürmek için başlık çubuğuna çift tıklayın. FluidWin'in pencere yerleştirmesi, yalnızca uygulama açıkken Windows'unkinin yerini alır; ayarlardaki **Animasyonlar** bölümünden Windows'unkine dönebilirsiniz. Yönetici olarak başlatılan uygulamaların pencerelerini FluidWin yerleştiremez.

### Özel imleçler

Bir imleç paketini (DeviantArt'takiler gibi bir `.zip`, `.rar` veya `.7z`) ayarların **İmleç** bölümüne sürükleyip bırakın. FluidWin hangi imlecin nerede kullanılacağını belirler ve açık olduğu sürece onları kullanır. FluidWin'i kapattığınızda Windows imleçleriniz geri gelir. Windows ayarlarının özel imleçleri uygulamadığı Windows derlemelerinde de çalışır.

### Ayarlar

Basit bölümlere ayrılan ayarlardan her özelliği açıp kapatabilirsiniz. Sekiz dilden birini, köşelerin şeklini, dock camının görünümünü ve FluidWin'in kendi duvar kâğıtlarından birini de seçebilirsiniz.

<p align="center">
  <img src="gif/impostazioni.gif" width="560" alt="Ayarlar penceresi">
</p>

...ve çok daha fazlası.

## 1.6.0'daki yenilikler

Bu sürüm ağırlıklı olarak hata düzeltmeleri ve ince ayarlar getiriyor. Ayrıca oyun kitaplığı ile menü ve önizlemeler için yeni görünümler var.

- **Oyun kitaplığı** (@CJKaufman, PR #25): Oyunlar görünümü Steam, Epic, GOG, Xbox, EA app, Ubisoft ve Battle.net'teki oyunlarınızı kapak görselleriyle birlikte bulur. Dock düğmesini Ayarlar > **Oyunlar** bölümünden açabilirsiniz; varsayılan olarak kapalıdır.
- **Tam ekran oyunları daha iyi algılama** (@CJKaufman, PR #34): Unreal, Unity, Source ve diğer motorların pencereleri ile kitaplığınızdaki oyunlar tanınır; böylece dock oyunun önüne çıkmaz.
- **Çentik aradan çekiliyor** (#57): Bir uygulama penceresi çentiğin altında kaldığında çentik ince bir çizgiye dönüşür. Altındaki tarayıcı sekmelerini görebilir ve tıklayabilirsiniz. Çentiği açmak için fareyi ekranın üst kenarında bekletin.
- **Sıvı cam menüler ve önizlemeler:** Sağ tık menüleri (Droplet, Capsules, Island) ve dock pencere önizlemeleri (Pedestal, Fan, List) için yeni stiller. Ayarlar > Genel bölümünde.
- **12 saatlik saat biçimi** (#60).
- **Arka plan uygulamalarını kapatma:** Denetim merkezinde önce Kapat'ı, uygulama yanıt vermezse Zorla kapat'ı kullanın.
- **Düzeltmeler:** Güncelleme sonrası yeni bir klasöre taşınan uygulamalar yeniden dock'a eklenebiliyor (#61). Arapça arayüzde Latin harfli metin artık ters görünmüyor. İndirilenler yığınından dosya sürüklemek FluidWin'i artık dondurmuyor. Pano geçmişindeki bir öğeyi yeniden kullanmak onu bir kez daha kopyalamıyor. Grafik sürücüsü sıfırlandığında cam pencereler yeniden çiziliyor. Ayrıntılı kod incelemesinin ardından çok sayıda küçük düzeltme de yapıldı.
- **Türkçe:** İki arayüz metni iyileştirildi ve Türkçe README güncellendi (@bugycugy, PR #52).

## Klavye kısayolları

| Tuşlar | İşlev |
|---|---|
| Alt+Tab | Açık pencerelerin genel görünümü |
| Win+Tab | Arama |
| Ctrl+Win+T | Etkin pencereyi her zaman üstte tutar veya bu özelliği kapatır |
| Win+Sol/Sağ | Etkin pencereyi ekranın yarısına yerleştirir |
| Win+Z | Etkin pencere için düzen seçer |
| Ctrl+Alt+Shift+F12 | Acil çıkış: FluidWin yanıt vermese bile kapatır ve Windows'u eski hâline getirir |

## Nasıl denenir?

1. **[En son sürüme](https://github.com/clooudfn/FluidWin/releases/latest)** gidin ve **Assets** bölümünden `FluidWin-x.y.z.zip` dosyasını indirin.
2. Arşivi istediğiniz yere çıkarın ve `FluidWin.exe` dosyasını açın.

Hepsi bu. Kurulum gerekmez, başka bir şey indirmeniz de gerekmez.

> Windows, “Windows bilgisayarınızı korudu” uyarısı gösterebilir. Bu, dijital imzası olmayan yeni uygulamalarda olur. Önce **Daha fazla bilgi**, ardından **Yine de çalıştır** seçeneğine tıklayın.

**Windows 11** gerekir.

## Nasıl kapatılır?

FluidWin'den şu yollarla çıkabilirsiniz:

- Dock'ta boş bir yere sağ tıklayıp **FluidWin'den çık** seçeneğini seçin.
- **Ayarlar** > **Genel** > **FluidWin'den çık** yolunu izleyin.
- **Denetim merkezini** (dock'un en sağındaki simge) açıp **Arka planda** > **FluidWin** > **Çıkış** yolunu izleyin.
- Acil çıkış için **Ctrl+Alt+Shift+F12** tuşlarına basın. Bu kısayolu ayrı, küçük bir FluidWin işlemi yönetir. FluidWin donarsa bile çalışır: uygulama yanıt vermediğinde zorla kapatılır ve Windows yine eski hâline döner.

FluidWin'den çıktığınızda (uygulama çöktüğünde veya Görev Yöneticisi'nden kapatıldığında da) Windows eski hâline döner: görev çubuğu geri gelir, pencereler yeniden görünür ve opak olur, Windows'un kendi animasyonları, pencere yerleştirmesi, imleçleri ve “her zaman üstte” durumu geri yüklenir, dock'a ayrılan alan serbest kalır. FluidWin hiçbir zaman Windows sistem dosyalarını değiştirmez.

Tek istisna: **FluidWin bildirimlerini** açtıysanız Windows bildirim başlıkları, bu seçeneği kapatana kadar devre dışı kalır. Çünkü Windows bu ayarı yalnızca oturum açarken okur.

Her özelliği ayarlardan açıp kapatabilirsiniz. FluidWin'i tamamen kaldırmak için uygulamadan çıkın ve klasörünü silin.

## Güncellemeler

Burada yeni bir sürüm yayımlandığında FluidWin bir sonraki açılışta sağ üst köşede küçük bir kart gösterir. **İndir**'e tıkladığınızda yeni sürümü bu sayfadan indirir, dosyanın yayımlanan dosyayla birebir aynı olduğunu doğrular, kendini yeni sürümle değiştirir ve yeniden başlar. Siz tıklamadıkça hiçbir işlem yapılmaz. Ayarlarda **Genel** > **Güncellemeleri denetle** seçeneğinden denetimi kapatabilirsiniz.

## FluidWin nasıl geliştiriliyor?

FluidWin, Claude Code ile geliştirilen yapay zekâ destekli bir projedir.

Her kod satırını kendim yazmıyorum. Benim görevim vizyonu belirlemek, deneyimi tasarlamak, mimari kararları almak, geliştirme sınırlarını koymak, uygulamayı incelemek, sonuçları test etmek ve yazılım amaçlandığı gibi davranana kadar her geliştirme adımına yön vermek.

Yapay zekâ projenin sahibi değil, geliştirme aracıdır.

Temel tasarım ilkelerimden biri FluidWin'in sisteme mümkün olduğunca az müdahale etmesi. İşletim sisteminin yerini almaya ya da onu kökten değiştirmeye çalışmak yerine Windows'un üzerinde çalışıyor.

Açık bir hedef, dikkatli denetim, test ve kişisel sorumlulukla birleştiğinde yapay zekâ destekli geliştirmenin anlamlı yazılımlar ortaya çıkarabileceğine inanıyorum.

Kaynak kodu açık; herkes FluidWin'in nasıl çalıştığını inceleyebilir ve sonucu kendisi değerlendirebilir.

## Bilmekte fayda var

- Bu hâlâ bir **erken sürüm**. Kendi bilgisayarımda dikkatle test ettim, ama dünyadaki her bilgisayarda değil. Bir şey çalışmazsa [Sorunlar](https://github.com/clooudfn/FluidWin/issues) bölümünde bana bildirin. Ayarlarda **Genel** > **Tanılama** > **Kopyala** ile kişisel veri içermeyen kısa bir rapor alıp bildiriminize yapıştırabilirsiniz.
- Arayüz **İtalyanca, İngilizce, İspanyolca, Fransızca, Almanca, Portekizce (Brezilya), Arapça ve Türkçe** dillerinde kullanılabilir; dili ayarlardan değiştirebilirsiniz. İtalyanca ve İngilizce dışındaki çeviriler yeni. Kulağa tuhaf gelen bir şey varsa bana bildirin.
- Yönetici izni istemez, Windows dosyalarına dokunmaz ve başka uygulamalara kod enjekte etmez.
- Yalnızca hava durumu ve şehir araması ([Open-Meteo](https://open-meteo.com)), haberler (ANSA, BBC News, The Guardian veya Al Jazeera'nın herkese açık akışları) ve açılışta GitHub'da yeni sürüm olup olmadığını denetlemek için internete bağlanır. Kişisel veri gönderilmez.

## Koda göz atmak isteyenler için

Kodun tamamı burada ve C++ ile yazıldı. Derlemek için [MSYS2](https://www.msys2.org) ile `mingw-w64-ucrt-x86_64-gcc` gerekli. Ardından `compila.ps1` dosyasını çalıştırın.

## Çeviriler

FluidWin'i çevirenlere teşekkürler: Türkçe için @bugycugy, Arapça için @ahmdmusa.

## Lisans

[MIT](../LICENSE): özgürce kullanabilir, değiştirebilir ve paylaşabilirsiniz. (c) 2026 Clooudy.

FluidWin bağımsız bir projedir; Microsoft ile bağlantısı yoktur.
