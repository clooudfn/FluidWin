[English](../README.md) | **Türkçe**

# FluidWin

> Bu sayfa, [İngilizce README](../README.md) dosyasının Türkçe çevirisidir. Sürüm notları yalnızca İngilizce sürümde yer alır.

**Windows, sıfırdan yeniden tasarlandı. Tek bir kişiden, sevgiyle.**

FluidWin benim küçük kişisel projem. Bir gün Windows daha yumuşak, daha canlı ve kullanması daha keyifli olsaydı
nasıl hissettirirdi diye merak ettim. Ben de onu parça parça yeniden tasarlamaya başladım.

Windows 11'in üstünde çalışan ve görünümünü ile hissini değiştiren bir uygulama. Kapattığınızda Windows tam eski
hâline döner.

<p align="center">
  <img src="gif/genio.gif" width="560" alt="Dock'a küçülen ve oradan geri çıkan bir pencere">
</p>

## Sırada ne var

- **1.6.0, @CJKaufman'ın gönderdiği pull request'leri getirecek**: oyun başlatıcısı, widget sekmesi ve pano açılır
  penceresi gibi. 1.5.0 zemini sağlamlaştırdığı için artık sıra onlarda.

## Neler yapıyor

### Dock

Dock, görev çubuğunun yerini alır. Uygulamalarınızı gösterir; bir uygulamanın yeni bildirimi olduğunda simgesinde
küçük bir sayı belirir. Sonda bir **İndirilenler** yığını (son dosyalarınızı görmek için tıklayın) ve dosyaları
silmek için üzerine sürükleyebileceğiniz **Geri Dönüşüm Kutusu** bulunur.

Fareyi bir uygulamanın üzerinde tutun: pencerelerinin **canlı önizlemeleri** simgenin arkasından yükselir. Bir
uygulamaya sağ tıklayarak **komutlarına** ulaşın (yeni pencere, son dosyalar vb.; Windows'un gösterdiklerinin
aynısı), simgeleri sürükleyerek **yeniden sıralayın** ve görmek istemediğiniz uygulamaları gizleyin. Dock ekranın
**altında, üstünde, solunda veya sağında** durabilir (**Alt** tuşunu basılı tutup başka bir kenara sürükleyin);
masaüstünü göstermek ve pencerelerinizi geri getirmek için düğmeleri vardır.

Birden fazla ekran kullanıyorsanız fareyi diğer ekranın kenarına götürün, dock oraya geçer.

### Çentik

Ekranın üstünde saati gösteren küçük bir çentik (notch) bulunur. Bir şey olduğunda büyür ve onu gösterir:
değiştirdiğinizde ses düzeyi, gelen bildirimler, çalan şarkı ve denetim düğmeleri, bir de zamanlayıcı.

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

Çentiğin bir de **rafı** var: dosyaları çentiğe sürükleyip orada bekletin, sonra ihtiyacınız olan yere sürükleyip
bırakın. Bir uygulama mikrofonu veya kamerayı kullanırken küçük bir nokta yanar; kulaklık taktığınızda ya da pil
azaldığında kısa bir bildirim görünür. Çalan şarkıya tıklarsanız onu çalan uygulamaya geçersiniz. Temiz bir ekran
tercih ediyorsanız çentik, gösterecek bir şeyi olana kadar gizli kalabilir.

### Denetim Merkezi

Dock'un son simgesi Denetim Merkezi'ni açar. Her şey aynı cam panelin içinde açılır: Wi-Fi, Bluetooth, koyu tema,
uyanık tut, sessiz mod (belirli bir süre için de), zamanlayıcı, mikrofon, bildirimler, takvim, hava durumu ve
haberler (şehri, haber kaynağını ve °C veya °F birimini siz seçersiniz). Tam orada bir **Wi-Fi ağı**
seçebilirsiniz; takvim Windows takvimini izler, Miladi takvim seçili olmadığında da. Dizüstü bilgisayarlarda pili ve
kalan süreyi de gösterir.

<p align="center">
  <img src="gif/centro.gif" width="320" alt="Dock'tan açılan Denetim Merkezi">
  &nbsp;&nbsp;
  <img src="gif/mixer.gif" width="320" alt="Denetim Merkezi'ndeki ses karıştırıcısı">
</p>

Buradan **ses karıştırıcısını** da açarsınız: her ses çıkışının ses düzeyi ve altında, çalan her uygulama için ayrı
bir ses düzeyi. Yanında, en son kopyaladıklarınızı gösteren **pano geçmişi** bulunur.

### Hareket eden pencereler

Pencereler cin efektiyle **dock'a küçülür** ve oradan geri çıkar. Küçük bir sıçramayla **açılır ve kapanır**;
sürüklerken içerikleri canlı kalarak biraz "jöle gibi" olurlar.

<p align="center">
  <img src="gif/gelatina.gif" width="640" alt="Sürüklenirken esneyen bir pencere">
</p>

### Sağ tık menüsü

Masaüstünde ve Dosya Gezgini'nde sağ tık menüsü her şeyi tek yerde toplar: artık "Daha fazla seçenek göster" yok.
Windows menüsündeki girdilerin aynısını küçük simgelerle, hızlı bir **Yönetici olarak çalıştır** seçeneğiyle ve
altta, fareyi üzerine getirince kalan girdileri gösteren bir okla sunar.

<p align="center">
  <img src="gif/menu-destro.gif" width="560" alt="Dosya Gezgini'nde sağ tık menüsü">
</p>

### Arama ve genel bakış

**Win+Tab** aramayı açar: uygulamalar, dosyalar ve klasörler (Windows arama dizininden), ayarlar ve hızlı
hesaplamalar; bu sırada ekranın kenarlarını bir renk dalgası aydınlatır. **Alt+Tab** açık tüm pencerelere genel
bakışı açar ve Windows'unkiyle aynı şekilde kullanılır: Alt'ı basılı tutun, geçmek için Tab'a basın, bırakınca
geçiş yapılır.

<p align="center">
  <img src="gif/ricerca.gif" width="640" alt="Renkli kenarlarıyla arama">
</p>

### Yaslama

Bir pencereyi ekranın üst kenarına sürükleyerek büyütün, sol veya sağ kenarına sürükleyerek ekranın yarısını
kaplatın, bir köşeye sürükleyerek dörtte birini kaplatın. Cam bir önizleme pencerenin nereye gideceğini gösterir ve
pencere yerine kayar. Klavyeden **Win+Sol** ve **Win+Sağ** aynı işi yapar. Bir düzen seçmek için fareyi büyütme
düğmesinin üzerinde tutun (veya **Win+Z**'ye basın): iki yarım, üçte iki ile üçte bir, üç sütun ya da dört çeyrek.
Büyütülmüş bir pencereyi başlık çubuğundan sürükleyerek ayırın, eski boyutuna döndürmek için başlık çubuğuna çift
tıklayın. FluidWin'in yaslaması, Windows'unkinin yerini yalnızca FluidWin açıkken alır (Ayarlar'da
**Animasyonlar** bölümünden geri dönebilirsiniz). Yönetici olarak başlatılan uygulamalar FluidWin ile
yaslanamaz.

### Özel imleçler

Bir imleç paketini (DeviantArt'ta bulduklarınız gibi bir `.zip`, `.rar` veya `.7z`) ayarların **İmleç**
bölümüne bırakın: FluidWin hangi imlecin nereye gideceğini çözer ve açık kaldığı sürece onu kullanır. FluidWin
kapanınca Windows imleçleriniz geri gelir. Windows ayarlarının özel imleçleri uygulamadığı Windows sürümlerinde de
çalışır.

### Ayarlar

Her özellik, basit bölümlere ayrılmış ayarlardan açılıp kapatılabilir. Ayrıca dili (sekiz dil), köşelerin
biçimini, dock camının görünümünü ve FluidWin'in kendi duvar kağıtlarından birini de seçersiniz.

<p align="center">
  <img src="gif/impostazioni.gif" width="560" alt="Ayarlar penceresi">
</p>

...ve çok daha fazlası.

## Klavye kısayolları

| Tuşlar             | Ne yapar                                                                                           |
|--------------------|----------------------------------------------------------------------------------------------------|
| Alt+Tab            | Açık pencerelere genel bakış                                                                       |
| Win+Tab            | Arama                                                                                              |
| Ctrl+Win+T         | Etkin pencereyi her zaman üstte tut (veya bırak)                                                   |
| Win+Sol/Sağ        | Etkin pencereyi ekranın yarısına yasla                                                             |
| Win+Z              | Etkin pencere için bir düzen seç                                                                   |
| Ctrl+Alt+Shift+F12 | Acil çıkış: FluidWin'den çıkar ve FluidWin yanıt vermese bile Windows'u eski hâline getirir        |

## Nasıl denerim

1. **[Son sürüme](../../../releases/latest)** gidin ve `FluidWin-x.y.z.zip` dosyasını indirin (**Assets**
   altında).
2. Herhangi bir yere çıkarın ve `FluidWin.exe` dosyasını açın.

Hepsi bu. Kurulacak ve indirilecek başka bir şey yok.

> Windows "Windows bilgisayarınızı korudu" diyebilir: dijital imzası olmayan yeni uygulamalarda bu olur.
> **Ek bilgi**'ye, sonra **Yine de çalıştır**'a tıklayın.

**Windows 11** gerekir.

## Nasıl kapatırım

Şunlardan biri FluidWin'den çıkar:

- dock'un boş bir yerine sağ tıklayın, ardından **FluidWin'den çık**;
- **Ayarlar**, **Genel**, **FluidWin'den çık**;
- **Denetim Merkezi** (dock'un sağındaki son simge), ardından **Arka planda**, **FluidWin**, **Çık**;
- **Ctrl+Alt+Shift+F12**, acil çıkış. Küçük, ayrı bir FluidWin işlemi tarafından yürütülür; bu yüzden FluidWin
  donsa bile çalışır: FluidWin yanıt vermezse zorla kapatılır ve Windows yine de eski hâline getirilir.

FluidWin kapandığında (veya çöktüğünde ya da Görev Yöneticisi'nden kapatıldığında) Windows eski hâline döner: görev
çubuğu geri gelir, pencereler yeniden görünür ve opak olur, Windows'un kendi animasyonları, Yaslama, imleçleri ve
"her zaman üstte" ayarı geri yüklenir ve dock için ayrılan alan serbest bırakılır. FluidWin, Windows sistem
dosyalarını asla değiştirmez.

Bir istisna: **FluidWin bildirimleri**ni açtıysanız Windows bildirim başlıkları, siz bu seçeneği kapatana kadar
kapalı kalır; çünkü Windows bu ayarı yalnızca oturum açtığınızda okur.

Ayarlardan her özelliği ayrı ayrı açıp kapatabilirsiniz. FluidWin'i tamamen kaldırmak için uygulamadan çıkın ve
klasörünü silin.

## Güncellemeler

Burada yeni bir sürüm yayımlandığında FluidWin, bir sonraki açılışında sağ üst köşede küçük bir kartla size
haber verir. **İndir**'e tıklayın: yeni sürümü bu sayfadan indirir, dosyanın yayımlananın birebir aynısı olduğunu
denetler, kendini değiştirir ve yeniden başlar. Siz tıklamadıkça hiçbir şey olmaz. Denetimi ayarlarda **Genel**,
**Güncelleştirmeleri denetle** bölümünden kapatabilirsiniz.

## FluidWin nasıl yapıldı

FluidWin yapay zekâ destekli bir proje; Claude Code ile geliştirildi.

Her kod satırını kendim yazmıyorum. Benim rolüm vizyonu belirlemek, deneyimi tasarlamak, mimari kararlar vermek,
geliştirme sınırlarını koymak, uygulamayı gözden geçirmek, sonuçları test etmek ve yazılım istediğim gibi
davranana kadar her yinelemeye yön vermek.

Yapay zekâ uygulama aracıdır, projenin sahibi değil.

Temel tasarım ilkelerimden biri FluidWin'i olabildiğince müdahalesiz tutmak: işletim sistemini değiştirmeye ya da
derinlemesine kurcalamaya çalışmak yerine Windows'un üstünde çalışır.

Yapay zekâ destekli geliştirmenin; net bir yönlendirme, dikkatli denetim, test ve kişisel sorumlulukla birleştiğinde
anlamlı yazılımlar ortaya çıkarabileceğine inanıyorum.

Kaynak kodu herkese açık; herkes FluidWin'in nasıl çalıştığına bakıp sonucu kendi başına değerlendirebilir.

## Bilmeniz gerekenler

- Bu hâlâ **erken bir sürüm**. Kendi bilgisayarımda dikkatle denedim ama dünyadaki her bilgisayarda değil. Bir şey
  çalışmazsa [Issues](../../../issues) bölümünden bana söyleyin. Ayarlarda **Genel**, **Tanılama**, **Kopyala**
  size oraya yapıştırmanız için (kişisel veri içermeyen) kısa bir rapor verir.
- Arayüz şu dillerde sunuluyor: **İtalyanca, İngilizce, İspanyolca, Fransızca, Almanca, Portekizce, Arapça ve
  Türkçe** (ayarlardan değiştirebilirsiniz). İtalyanca ve İngilizce dışındaki çeviriler yenidir: bir şey tuhaf
  okunuyorsa bana söyleyin.
- Yönetici hakları istemez, Windows dosyalarına dokunmaz ve başka uygulamalara kod enjekte etmez.
- Yalnızca hava durumu ve şehir araması ([Open-Meteo](https://open-meteo.com)), haberler (ANSA, BBC News, The
  Guardian veya Al Jazeera'nın herkese açık beslemeleri) ve açılışta GitHub'a yeni sürüm olup olmadığını sormak için
  internete çıkar (kişisel veri gönderilmez).

## Kodu incelemek isteyenler için

Hepsi burada, C++ ile. Derlemek için `mingw-w64-ucrt-x86_64-gcc` paketiyle [MSYS2](https://www.msys2.org)
gerekir; ardından `compila.ps1` dosyasını çalıştırın.

## Lisans

[MIT](../LICENSE): özgürce kullanabilir, değiştirebilir ve paylaşabilirsiniz. (c) 2026 Clooudy.

FluidWin bağımsız bir projedir, Microsoft ile bağlantısı yoktur.
