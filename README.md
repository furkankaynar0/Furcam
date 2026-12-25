<p align="center"><img src="resources/furcam-logo.png" width="220" alt="FurCAM logosu"></p>

# FurCAM

Kalıp işleme odaklı, Windows için C++ ile yazılmış CAM programı. İki ayrı programdan oluşur, tek kurulumla ikisi birden kurulur:

- **FurCam** (`FurCam.exe`, v0.58): tek kısayol. Açılınca yalnız başlangıç ekranı gelir; Freze, Torna veya Tel Erozyon seçilir, seçilen program bütün özellikleriyle açılır. Son kullanılan dosyalar üç programdan birlikte listelenir.
- **FurCam Freze** (`FurCamFreze.exe`): 3 eksen freze, proje dosyası `.fcam`
- **FurCam Torna** (`FurCamTorna.exe`): CNC torna (C ekseni dahil), proje dosyası `.tcam`
- **FurCam Tel Erozyon** (`FurCamTel.exe`, v0.59): DXF / DWG çiziminden ya da STL modelden Sodick VZ300L / Mitsubishi FX30 programı. Solda Unsur Ağacı: matris (iç konturlar), delikler (çapa göre gruplu), dış konturlar (zımba), açık konturlar. İşaretli unsurlar kesilir; seçilen unsur önizlemede sarı görünür. Proje dosyası `.telcam` (v0.73): çizim, seçilen konturlar, başlangıç delikleri, pasolar ve ayarlar.
- **Kaydedilmemiş iş koruması (v0.73):** üç program da kapatırken ya da başka iş açarken sorar. 2 dakikada bir otomatik kayıt alınır (dişli menüsünden 1-10 dk ya da kapalı); program kaydetmeden kapanırsa sonraki açılışta iş geri yüklenir. FurCam Torna'da geri al / yinele (Ctrl+Z / Ctrl+Y).
- **Modelleme (v0.81):** Freze'de Parça adımının solunda ayrı bölüm. Çizgi, yay, daire, dikdörtgen, çokgen, kanal, eğri, yazı ile serbest çizim; kırp, uzat, köşe R / pah, ofset, aynala, çoğalt; ölçüler ve bağlar (teğet, eş merkez, dik, paralel, eşit, simetrik...) sonradan değişir. Katıda Yükselt, Kes, Döndür, Süpür, Geçiş, Delik (M3-M24 cıvata ölçüleri), Radüs, Pah, Kabuk, Eğim, Çoğalt, Aynala, Birleştir, Blok, Silindir, Delik kapat, Taşı / ölçekle (çekme payı). DXF / DWG çizim olarak, STEP parça olarak alınıp düzenlenir. "Parçaya aktar" modeli Parça adımına STEP olarak geçirir; adımlar `.fcam` projesinde saklanır.
- **NC Kontrol (v0.74):** üç programda NC Kod > Kontrol. Yazılan, elle değiştirilen ya da dosyadan açılan eski bir NC programını okuyup takım hareketlerini çizer, satır satır oynatır; eksik F / devir / G43, bozuk yay, noktasız ölçü gibi şüpheli satırları listeler. Freze ve Torna'da kodun kaldırdığı talaşı ve çarpmaları da gösterir.
- **Torna simülasyonu (v0.74):** C ekseni freze ve deliklerin kaldırdığı talaş kütükte görünür (2D kesit ve 3B); kesme kateriyle çubuk çekme oynatılır.
- **Mengene / bağlama ve ikinci bağlama (v0.75):** FurCam Freze'de kendi mengenenin ölçüleri (çene genişliği, yüksekliği, açıklık, tutma boyu), pabuç ya da bağlamasız seçimi; simülasyon ve çarpışma kontrolü bu ölçülerle çalışır. "Parçayı Çevir" aynı projede ikinci bağlamayı açar (G55, G56...); bağlamalar ayrı ayrı ya da arada M00 ile tek programa yazılır.
- **İşlem şablonu (v0.76):** Freze ve Torna'da İşleme > Araçlar > İşlem şablonları. Beğenilen işlemler ayarları ve takımlarıyla saklanır; yeni parçada unsurlar (cep, aynı çapta delik, diş, kanal) yeniden eşleşir, derinlikler parçaya göre ayarlanır.
- **Kesme değerlerim (v0.76):** işleme sağ tık > "Kesme değerlerini sakla". Aynı takım, malzeme ve işlem türünde yeni işlem bu devir ve ilerlemeyle açılır (yıldız işareti). Tornada kesme hızı saklanır, devir çapa göre hesaplanır.
- **Tezgah başı kağıdı (v0.76):** NC Kod > Tezgah kağıdı. Resim, sıfır yeri, bağlama, takımlar, işlemler ve süre A4 PDF olarak; her bağlama ayrı sayfa.
- **Tornada kılavuz (v0.82):** eksende (G84), C ekseninde alından (G84) ve yandan (G88) kılavuz. Rijit kılavuz kodu M29 yazılır, Tezgah Ayarı'ndan değiştirilir ya da boş bırakılır (yüzer tutucu). İlerleme adımdan gelir; ön delik yoksa, çapı uymuyorsa ya da kısa kalıyorsa uyarır. Depoya M4 - M20 kılavuzlar eklendi.
- **Tornada Unsur İşle (v0.82):** bulunan unsurlardan alın, punta, delik, kaba, bitirme, kanal, C ekseni ve kesme işlemlerini takımlarıyla kendiliğinden hazırlar. Liste eklenmeden önce gösterilir, takım numaraları orada verilir. Diş ve kılavuz modelden kesin anlaşılmadığı için işaretsiz gelir.
- **Kademeli delik (v0.83):** aynı eksendeki delik, silindir başlı cıvata havuzu ve havşa tek unsur olarak bulunur; Unsurları otomatik işle hepsini doğru sırayla programlar.
- **Gerçek kütük (v0.83):** kütük kutu yerine STL / STEP dosyasından (döküm, kaba kesilmiş parça) ya da önceki bağlamanın simülasyonundan alınır. Kaba işleme boşta kesmez, simülasyon gerçek kütükten başlar.
- **Çoklu parça (v0.83):** tablaya aynı parçadan birden çok bağlanır: dizi (G52, tek sıfır) ya da her parçaya ayrı sıfır (G54-G59, G54.1 P). Her takım bütün parçaları işler, sonra değişir.
- **Ters açı (v0.83):** İşleme > Bitirme > Ters açı. T kanal, lolipop ya da kırlangıç frezesiyle üstten görünmeyen duvarlar (T kanal, yan yuva) işlenir; takımın boynu ve tutucusu modele göre denetlenir. Çıkıntının altında kalkan talaş simülasyonda görünür (v0.89).
- **Yolu düzelt (v0.83):** İşleme > Araçlar > Yolu düzelt. Hesaplanan yolda paso silinir, bölünür, kutuyla kırpılır, geçiş yüksekliği ve ilerleme değiştirilir. Düzeltme projede saklanır; yol değişirse uygulanmaz ve uyarır.
- **Ölçme (v0.84):** sağdaki Ölç düğmesi (M). İki nokta, iki yüzey arası, delik çapı, radüs, açı ve et kalınlığı; Modelleme, Torna 3B ve Tel çiziminde de var.
- **Yeni sürüm haberi (v0.84):** program açılınca yeni sürüm varsa söyler; İndir ve kur düğmesi dosyayı indirir, doğrular ve kurar. Dişli menüsünden kapatılabilir.
- **Maliyet ve teklif (v0.84):** NC Kod > Maliyet. Saat ücreti, malzeme, takım ve adetten parça maliyeti ve birim fiyat çıkar; müşteriye teklif PDF'i yazılır (maliyet ayrıntısı görünmez). Ücretler yalnız bu bilgisayarda saklanır.
- **Takım ömrü (v0.84):** NC Kod > Takım ömrü. Parça bitince adet eklenir, takımların kestiği dakika birikir; sınır dolunca NC kodu oluştururken uyarır.
- **NC karşılaştırma (v0.84):** NC Kod > NC Karşılaştır. Eski ve yeni program yan yana, değişen satır ve sözcükler renkli.
- **Tel: tutma bağı (v0.85):** Kesim > Tutma bağı. Göbekler küçük bağla durur; gece bütün konturlar (istenirse ince pasolarıyla) kesilir, program M00 ile durur, bağlar en sona kalır.
- **Tel: 3B simülasyon (v0.85):** Kesim > 3B simülasyon (F8). Telin yolu, düşen göbek ya da parça, konik duvar.
- **Tel: STEP / IGES (v0.85):** tel yönü modelden bulunur; daire ve yaylar tam ölçüsüyle gelir, eğik duvarlı kontur 4 eksen olur, boydan boya geçmeyen cepler alınmaz.
- **Modelleme: çıkma kontrolü (v0.86):** Kalıp, resim > Çıkma kontrolü. Yüzeyler çekme yönüne göre renklenir: ters açı kırmızı, dik duvar turuncu, az eğim sarı.
- **Modelleme: kalıp ayır (v0.86):** parçadan çekme paylı üst ve alt blok; düz bölme yüzeyi, içteki boşluk maça olur, delikler iç yüzeyde kapanır.
- **Modelleme: teknik resim (v0.86):** ön, üst, soldan, perspektif ve kesit; ölçüler, delik yazıları ya da çizelgesi, antet. PDF ve gerçek ölçüde DXF.
- **Kaydederken kontrol (v0.87):** NC dosyası yazılmadan önce kod geri okunur, yolla ve parçayla karşılaştırılır; dalma, çarpma, eksik derinlik varsa kaydetmeden önce sorulur. Dosya yazıldıktan sonra diskten okunup denetlenir. NC kod seçeneklerinden kapatılabilir.
- **Freze: modeli yenile (v0.87):** Dosya > Modeli Yenile. Parçanın değişmiş hali açılır, delik ve cepler yerine ve ölçüsüne göre eşlenir, yalnız etkilenen işlemler yeniden hesaplanır. Değişen yerler turuncu, yeni yerler yeşil, olmayanlar kırmızı görünür.
- **Freze: yüzey seçerek işleme (v0.88):** İşleme > Yüzey seç. Modelde işlenecek (turkuaz) ve korunacak (kırmızı) yüzeylere tıklanır, bitirme yalnız seçilen yerde çalışır, takım korunan yüzeylerden koruma payı kadar uzak durur. Paralel, Z seviye, sabit aralık, yüzey formu, taban finiş, köşe temizleme ve son pasoda. Sonradan: işleme sağ tık > Yüzeylerini değiştir. Modeli Yenile'de yüzeyler yeniden eşlenir.
- **Freze: gerçek kalan malzemeden artık kaba (v0.88):** Artık kaba > Kütük Tipi > Kalan Malzeme. Önceki bütün işlemler simüle edilir, yalnız gerçekten malzeme kalan yerlere gidilir. Önceki bir işlem değişirse artık kaba da yeniden hesaplanır.
- **Freze: arka planda hesap (v0.89):** işlem listeye hemen eklenir, yolu arka planda hesaplanır; bu sırada yeni işlem hazırlanabilir. Listede yüzde ve sıra görünür, alt çubuktaki Durdur hesabı keser. Simülasyon ve NC kodu sıradakilerin bitmesini bekler.
- **Freze: hassas bölge (v0.89):** simülasyonda Hassas bölge'ye basıp parçaya tıklayınca yalnız o yer 0,005 - 0,08 mm ızgarayla yeniden kesilir; takım izi, ince kalan malzeme ve küçük dalma görünür. T kanal, lolipop ve kırlangıç frezesinin çıkıntı altında açtığı boşluk da çizilir.
- **Tezgah süresi (v0.89):** Freze ve Torna'da NC Kod > Tezgah süresi. Hızlı hareket, ivme ve takım değişimi tezgaha göre girilir; tezgahta ölçülen süre yazılınca sonraki tahminler, tezgah kağıdı ve maliyet hesabı buna göre düzeltilir.
- **İş arşivi (v0.90):** üç programda Dosya > Arşive Kaydet. Proje, NC kodu ve tezgah kağıdı müşteri, parça no ve revizyona göre saklanır; her kayıt ayrı durur, İş Arşivi'nden aranıp geri açılır.
- **Freze: program başı ve sonu (v0.90):** dişli menüsü > Program başı ve sonu. Program başı, takım değişimi ve program sonu satırları düzenlenir, programdaki hali yanında görünür; tehlikeli satır (G91 açık kalması gibi) kabul edilmez.
- **Kılavuz (v0.90):** F1. Aranabilir, resimli; bulunulan adımın sayfası açılır, örnek iş tek tıkla açılır. Kısayol listesi Shift+F1 oldu. Konular: `resources/kilavuz/kilavuz.txt`.
- **Hata bildir (v0.90):** dişli menüsü. Açıklama, ekran görüntüsü, proje ve program kaydı tek zip dosyasında; program hiçbir yere göndermez.
- **Tezgah denemeleri (v0.91):** üç programda NC Kod > Tezgah denemeleri. Tezgahta doğrulanmamış kodlar (G52 / G54.1 P çoklu parça, ters açı, 4. eksen, M29 kılavuz, G12.1 / G07.1, çubuk çekme, tel tutma bağı, konik, 4 eksen) için parçasız çalışan kısa programlar ve kontrol listesi. "Çalıştı" işaretlenene kadar bu kodu kullanan program kaydedilirken uyarılır.
- **Ayar yedeği (v0.87):** dişli menüsü > Ayar yedeği. Takım deposu, kesme değerleri, şablonlar ve ayarlar tek dosyada; her gün kendiliğinden yedeklenir, yeni bilgisayara taşınır.

Hedef makine: **Wellon VMC 1160, Mitsubishi M80 kontrol**, takım tutucu **BT40 ER32 pens**.

> **Güvenlik:** FurCAM'in ürettiği hiçbir G-code makinede doğrudan çalıştırılmamalıdır. Önce programın kendi simülasyonunda, sonra bağımsız bir G-code simülatöründe kontrol edin ve makinede Z yukarı kaydırılmış şekilde havada deneyin.

## İndirme

En son sürüm GitHub'daki **Releases (Yayınlar)** bölümündedir.

- **Kurulum sihirbazı (önerilen):** `FurCAM-Setup-vX.Y.Z.exe` dosyasını indirip çalıştırın. FurCam Freze, Torna ve Tel Erozyon birlikte kurulur; Başlat menüsünde ve (isteğe bağlı) masaüstünde tek **FurCam** kısayolu oluşur (eski iki kısayol silinir). `.fcam` dosyaları FurCam Freze, `.tcam` dosyaları FurCam Torna, `.telcam` dosyaları FurCam Tel Erozyon ile açılır. Denetim Masası'ndan kaldırılabilir. Eski FurCAM kuruluysa üzerine güncellenir.
- **Taşınabilir sürüm:** `FurCAM-vX.Y.Z-windows-x64.zip` dosyasını bir klasöre çıkarıp `FurCam.exe`yi çalıştırın.

Windows SmartScreen "tanınmayan uygulama" uyarısı verirse "Ek bilgi > Yine de çalıştır" deyin (program dijital olarak imzalı değil).

Gereksinim: Windows 10/11 64 bit, OpenGL 3.3 destekli ekran kartı sürücüsü.

## Özellikler (v0.7)

**Kurulum**
- STL modeli açma (ASCII ve binary), DXF çizim içe aktarma (LINE, ARC, CIRCLE, LWPOLYLINE, POLYLINE)
- Hazır kalıp test parçaları: yarım küre boşluk, eğimli cep, derin kaburgalı cep, delikli kalıp plakası
- 3D görünüm: döndür (sol tuş), kaydır (orta / sağ tuş), yakınlaştır (tekerlek), hazır görünümler (0 izometrik, 1 üst, 2 ön, 3 sağ, F sığdır)
- Ham parça payları, G54 sıfırı (üst merkez, köşeler, alt merkez), makine stroğu kontrolü
- Malzeme seçimi (kalıp çeliği, sertleştirilmiş çelik, paslanmaz, dökme demir, alüminyum, bakır, grafit, plastik) ve buna göre devir / ilerleme önerisi; iş mili devir sınırı
- Takım deposu (BT40 ER32, sap en fazla 20 mm kontrolü, 24 cepli magazin), `%APPDATA%\FurCAM\FurCAM\takimlar.json`

**v0.7 yenilikleri: takım deposu (EdgeCAM düzeni)**
- **Takım deposu penceresi** (Takımlar > Takım kütüphanesi): Freze / Delik / Prob / Eklemeli sekmeleri, başlığa tıklayınca sıralanan tablo (Takım Tanımı, Max Kesme Boyu, Çap, Uç Açısı, Takım Kesme Boyu, Küçük Çap, Köşe Radyusu, Diş Açısı, Ağız, Takım No, Cep…), altta takım tipi filtre simgeleri, Araçlar (Görünüm / Oluştur / Düzenle / Sil / Kopyala), Filtre (ad, çap aralığı), İnç / Milimetre gösterimi, PDF takım listesi. Değişiklikler hemen `takimlar.json`'a yazılır
- **Takım penceresi:** Genel / Diğer / Yükleme / TakımDeposu / Spindle / Açılı Kafa sekmeleri; TakımDeposu adı + Bul…, Bağlama Tanımı, Açıklama, Takım No, Ofset (H), Grup Kodu, Kod No, Takım Tipi, Tip, Çap, Uç Radyusu, Açı, Diş Açısı, Küçük Çap, Küre Takım, Birimler, İlerleme Tipi. Sağdaki resim tıklanan ölçüyü kırmızı gösterir; Takım No'da 24 cepli magazin resmi
- 20 takım tipi: parmak, küre, köşe radyuslu, kanal, alın, pah, gravür, konik, kırlangıç, T-kanal, lolipop, diş frezesi; matkap, punta, rayba, kılavuz, havşa, bara; prob; nozul
- Takıma özel devir / ilerleme (mm/dk veya mm/dev), dönüş yönü (M3/M4) ve soğutma: işlem eklerken öneri yerine bunlar kullanılır. Post, G43 H için Ofset alanını kullanır
- İşlem penceresinde takım listesi simgeli; **Kütüphane…** düğmesiyle depodan takım seçilir, yeni takım oluşturulur

**v0.6 yenilikleri**
- **Ayar paneli (EdgeCAM düzeni):** Sıfırlama (XY 3×3 ızgara, Z üst/orta/alt, Kütük veya Parça referansı, "Nokta seç"), Taşı (parça ve/veya kütük, adım ve ok düğmeleri), Döndür (X/Y/Z ekseni, açı, dönme merkezi seçimi); hepsinde açıklayıcı resimler
- **Unsur bul penceresi:** 2B cep, 2B ada, açık cep, açık kontür, düzlemsel yüzeyler, dik delikler, 3B cep; Freze seçenekleri ve Delik seçenekleri (en büyük delik çapı, boydan boya / kör, benzer delikleri grupla); "parça → bulunan unsurlar" resmi
- **Gruplu, simgeli strateji menüsü** (EdgeCAM "Freze çevrimi" gibi) ve yeni stratejiler: taban finiş, köşe temizleme (kalem yolu), son kalem pasosu, sabit aralıklı, çürüterek kaba, diş açma (helis), gun drilling, gravür, yazı gravürü, eğri / sınır / iki eğri akışı / dairesel yansıtma, yüzey formunda işleme. Bu sürümde olmayanlar (beş eksen, eklemeli imalat, yüzey hattında tarama) soluk gösterilir

**Unsur bulma ve seçili unsura programlama (v0.5)**
- Model açılınca unsurlar otomatik bulunur ve ağaçta "Unsurlar" altında listelenir: delik (çap, boydan boya / kör, derinlik), dairesel cep (Ø25 üstü), cep (dik duvarlı, düz tabanlı), serbest form boşluk, düz yüzey
- Unsur seçimi: ağaçtan veya 3D ekranda unsura tıklayarak; Ctrl ile çoklu seçim, boş alana tıklayınca seçim temizlenir. Seçili unsurlar sarı çizilir
- Unsur seçiliyken eklenen her işlem yalnız o unsurlarda çalışır: adaptif / Z-seviye kaba takım merkezini unsur sınırında tutar, bitirme yolları unsura kırpılır, 2D cep / kontur / pah / delik unsurun sınırını ve Z değerlerini modelden alır. İşlem penceresinde unsur listesi düzenlenebilir
- **Delikleri programla (otomatik):** bulunan (veya seçili) delikleri çapa göre gruplar, kütüphanedeki aynı çaplı matkabı seçer, derinliği 3×D'den fazla olanlara G83, diğerlerine G81 uygular; boydan boya deliklerde uç alttan çıkar. Kütüphanede bulunmayan çaplar raporlanır
- Sağ tık menüsü (Unsurlar): seçili unsurlara işlem ekle, tüm delikleri seç, seçimi temizle

**İşlemler (İşlemler menüsü)**
- Yüzey temizleme (v0.11, EdgeCAM düzeninde pencere: Genel / Derinlik / Yaklaşma / Bağlantılar): dışarıdan içeriye halkalar veya açılı paralel pasolar, frezeleme tipi (sol / sağ), son pasoyu düzenle, kütük tipi (profil / 3D model / mevcut kütük), bölgesel işle, kalkmadan kes, yatay / dikey giriş-çıkış (açı, yarıçap, uzunluk, yuvarla), uzun (optimize / emniyet) ve kısa (düz / yumuşak) bağlantılar; giriş / bağlantı ilerleme yüzdeleri G-kodda F olarak
- 2D kontur: dış / iç / çizgi üzerinde, tırmanma veya geleneksel, iç konturda rampayla dalış
- 2D cep: adalı cepler, içten dışa ofset, rampayla dalış
- Delik: G81/G82 delme, G83 gagalama, G84 kılavuz (senkron, `,R1`)
- 3D Z-seviye kaba işleme: katman katman, pay bırakma, rampayla dalış, modeli oymayan Z-map hesabı
- **Kaba İşleme penceresi EdgeCAM düzeninde (v0.12):** Genel / Derinlik / Kontrol / Yaklaşma; strateji Forma Gör / Paralel / Dalgaformu, kütük tipi Önceki Takım (artık kaba). Ada ofseti, terskesim bul, altprogram (M98 H yerel altprogram, G91 gövde), prizmatik geometri, zigzag genişliği, NC çıktı tipi (G1 / G2-G3), talaş önle / talaş ilerlemesi (tam genişlikte kesim trokoidal), ilerlemeyi uyarla (kavramaya göre F), fikstür kontrolü, açılı kesim, ön delik çizgileri, dalma / yaklaşma ilerleme ve devir yüzdesi (S değişir), bağlantı metodu Her zaman kalk / Dipte kal / Otomatik + Tip, pasoya yaklaşma, XY yaklaşma, kısmi işleme
- **Z Seviye İşleme penceresi EdgeCAM düzeninde (v0.13):** Genel / Derinlik / Kontrol / Başlangıç-Bitiş / Yaklaşma / Bağlantılar. İşlenecek yüzeyi seç, radyus telafisi (G41 / G42 D, hızlıdan önce G40), yay ilerlemesini ayarla (iç yaylarda F düşer), çoklu paso, helisel (temizleme pasosu iptal), altprogram, alttan üste, geri çekilme, talaş yüksekliği (sığ yerde ara seviye), sürekli temas, katıyı koru, ofseti katıya uygula, boş terskesimleri sil, 3D dikey ofset, köşe stratejisi (köşede yavaşla), kontrol yüzeyleri, açılı kesim, sığ alanlar (atla / paralel pasolarla), ara Z seviye, 3D eğri toleransı, giriş / çıkış noktası, kapalı kontur yönü, başlangıç / bitiş uzatması, taşma, başlangıç ayarları (min/max, en uzun kenar, keskin köşe, giriş noktasına yakın), giriş / çıkış tipleri ve bağlantılar.
- **Delik penceresi EdgeCAM düzeninde (v0.14):** Genel / Derinlik / Kontrol / Filtre / Helisel / Derin Delik. Strateji Del (G81 / G82, gagalamada G73), Talaşkır (G83), Rayba (G85 / G89), Bara (G86), Helisel frezeleme (hatve, yaklaşma açısı / yayı, taban, ağız pahı, boşta / duvarda çıkış, G41 / G42), Derin delik (yaklaşma, ilk derinlik, delme, başlangıca dön: ayrı yön M3 / M4 / M5, devir, ilerleme, soğutma M8 / M9, içten soğutma M88 / M89). Kılavuz serbest / rijit (,R1), sağ / sol el (G84 / G74), ilerleme yüzdesi. R düzlemi referansı unsur / model / kütük, derinlik tam / şapka / diş, uç nokta / tam çap, gagalama güvenlik mesafesi ve azalma (açık gagalar). Sıralama yok / başa dön / en yakın / X-Y çift ve tek yön / ters, başlangıç köşesi, alternatif çözüm, G99, altprogram (konumlar M98 H), çevrimsiz (açık G0 / G1). Filtre: takım çapı, tamamlanmamış yay, en küçük / en büyük çap.
- **Taban Finish penceresi EdgeCAM düzeninde (v0.16):** Genel / Derinlik / Kontrol / Yaklaşma / Bağlantılar. Yeni motor: strateji forma göre (içe ofset halkaları), paralel (açı yönünde) ve sadece duvar dibi; işleme yönü aynı / ters / karışık, yana kayma, ofset, tolerans. Kontrol: açık cepleri kapa, son paso ekle (duvar dibi sonda), ada (plato üstleri), yuvarlamayı önle, NC çıktı tipi (çizgi yay, spline = 0,005 mm yay oturtma), duvar ofseti, minimum genişlik, sınır kontrolü, ara taban finish (birden çok paso), açılı kesim. Yaklaşma uzatma / taşma / giriş-çıkış, bağlantılar uzun / kısa.
- **Kanal işleme (yeni strateji, EdgeCAM düzeninde, v0.17):** Genel / Derinlik / Yaklaşma / Bağlantılar. Takım merkezi seçili açık veya kapalı çizgilerin üzerinde. Strateji 2D (başlangıç derinliğinden kesme derinliğine sabit Z pasoları) / 3D (çizgi model yüzeyine izdüşürülür, kanal yüzeyi izler). İşleme yönü tek yön / zigzag / ters, bağlantı kontrolü en kısa / seçim sırası, unsur adı, tolerans (çizgi sadeleştirme), çarpma kontrolünü iptal et. İşlem sonunda dip / geri çekil / emniyet, bağlantılı derinlik (unsurdan), ilerleme hızıyla yaklaş, paso ve son paso miktarı. Rampa (açı, en fazla uzunluk), başlangıç / bitiş uzatması, taşma, giriş / çıkış ve bağlantılar.
- **Pah penceresi EdgeCAM düzeninde (v0.18):** Genel / Derinlik / Kontrol / Başlangıç-Bitiş / Yaklaşma / Bağlantılar. Yeni pah motoru: takım ekseninin kenara uzaklığı ve uç derinliği takım açısı ile pah derinliğinden, uç ofsetinden veya takım temas noktası çapından hesaplanır. Pah tipi yok / var, açık ve kapalı kenarlar (iç / dış kendiliğinden), minimum yarıçap, telafi G41 / G42 ve radyus telafisi kaydı (D), Z ofseti, tolerans. Kesme pasoları (derinlik), zigzag genişliği (yana pasolar), NC çıktı tipi, çarpma kontrol boşluğu, XY yaklaşma, fikstür kontrolü, köşe stratejisi (yuvarlat / keskin / kırık). Giriş / çıkış noktası, varsayılan yön, uzatmalar, taşma, başlangıç noktası (seç / min-max / en uzun kenar / keskin köşe / giriş noktasına yakın).
- **Gravür ve yazı penceresi EdgeCAM düzeninde, yazı tipi seçimi (v0.19):** Genel / Derinlik / Yaklaşma / Bağlantılar; gravür ve yazı gravürü aynı pencere. Yeni motor: model tipi telkafes (düz Z) / yansıtma (model yüzeyine izdüşüm) / unsurlar; strateji zemin temizle (ofset halkaları) / finish (sınır konturu) / geometriyi izle / merkez çizgisi (V uçla, derinlik genişliğe göre). Dış formu işle, ofset, XY / Z ofset, yana kayma, tolerans. Derinlik: emniyet, başlangıç / kesme derinliği, gravür derinliği, paso, çıkıntıyı kırp. Yazıda Windows yazı tipleri (QFontComboBox), yükseklik, kalın / italik, konum, açı ve önizleme.
- **Paralel işleme penceresi EdgeCAM düzeninde (v0.20):** Genel / Derinlik / Kontrol / Yaklaşma / Bağlantılar. Yeni motor: her açıda paralel pasolar, yan kayma veya talaş yüksekliği, kesim yönü (tek yön / ters / karışık), frezeleme başlangıç tarafı, min / maks temas açısı, düzlemsel alanları hariç tut, dış sınırı yok say, yalnız yukarı veya aşağı kesim, dik alanlarda çapraz pasolar, ham parça üstünden derinlik pasoları, köşede yavaşla, nokta dağılımı, başlangıç / bitiş uzatması, 3D dikey ofset. Yol noktaları kesin CL ile düzeltilir; dik duvarlarda oyma olmaz.
- **Sabit aralıklı işleme penceresi EdgeCAM düzeninde (v0.21):** Genel / Derinlik / Kontrol / Yaklaşma / Bağlantılar. Yeni motor: halkalar işlenecek alanın sınırından yüzey üzerinde (3D) eşit uzaklıkta, dik duvarlarda da yan paso sabit. Yön içeriden-dışarı / dışarıdan-içeri, işleme yönü aynı / ters / karışık, ofset, yana kayma veya talaş yüksekliği, paso adedi (sınırdan kaç halka), tolerans; başlangıç / kesme derinliği, çıkıntıyı kırp; min / maks temas açısı, spline çıktısı, 3D dikey ofset, sınır kontrolü. Noktalar kesin CL ile düzeltilir.
- **İşlem paneli EdgeCAM düzeninde (v0.22):** "Talimatlar" başlığı, kök "Operasyon 1: Mitsubishi M80 3 eksen: toplam süre (sa:dk:sn.ss)", altında numaralı düz liste: Ayar, takım satırları (T.. Freze / Delik Takımları : çap ve tip), ikinci takımdan itibaren "Takımdeğiştir", işlemler açılır okla (süre, kesme uzunluğu, uyarılar). Takım deposu bu panelden kaldırıldı (şeritte Takım Deposu düğmesi duruyor).
- **Başlangıç derinliği göreli (v0.23):** Tüm işlem pencerelerinde Başlangıç Derinliği 0 = kütüğün (kütük yoksa parçanın) en üst noktası; + yukarı, - aşağı kaydırılır. Parça yüksekliği yazmak gerekmez. 0 girilince kütük üstü kullanılır.
- **Standart takım deposu (v0.24):** 83 hazır takım (parmak, küre, torus, kanal, kabuk, matkap, kılavuz, punta, havşa, pah, rayba, diş frezesi, gravür, lolipop, konik, T kanal, kırlangıç). Takım deposunda ve takım düzenleme penceresinde yanda takım + tutucu görseli; ölçü değiştikçe anlık güncellenir. Tutucu görseli tipe göre (ER pens, Weldon, hidrolik, shrink, mandren, kabuk, kılavuz).
- **Simülasyon oynatma (v0.25):** Simüle Et ile takım + tutucu (pens somunu, gövde, BT40 flanş) takım yolu boyunca hareket eder, ham parça kademeli işlenir. Alttaki çubukta Başlat / Durdur (Boşluk), Baştan, Sona (renkli sonuç ve çarpışma raporu), hız seçimi ve konum kaydırıcısı (ileri / geri) var. Takım değişince model değişir.
- **Kesme derinliği göreli (v0.26):** Tüm işlem pencerelerinde Kesme Derinliği başlangıç derinliğinden aşağı mm olarak girilir (5 = 5 mm derin). 0 = Model tabanı: modelin tamamı işlenir.
- **Proje dosyası ve nesne yakalama (v0.27):** DOSYA > Projeyi Kaydet (Ctrl+S) / Proje Aç (Ctrl+Shift+O): STL modeli, DXF çizimi, kütük ve sıfır ayarı, takımlar, tüm işlem ayarları ve hesaplanmış takım yolları tek .fcam dosyasında. Açınca yeniden hesaplamadan NC kodu kaydedilebilir. Nesne yakalama (F3): fare model kenar uçlarına, ortalarına, delik / daire merkezlerine ve çeyrek noktalarına yapışır (AutoCAD osnap gibi). Ayar kodu tools/gen_json.py ile üretilir; OpParams'a alan eklenince yeniden çalıştırın.
- **Unsur ve nokta seçimi tüm pencerelerde (v0.28):** Her strateji penceresinin Sınır sayfasında modelde tanınan unsurlar listelenir ve yandaki 3B görünümde parçaya tıklayarak seçilir. Giriş / çıkış (başlangıç) noktası "Parçadan seç" ile parça üzerinden, nesne yakalamayla seçilir. Çıkış noktası tüm stratejilerde: işlem bitince takım emniyet yüksekliğinde bu noktaya gider.
- **Takım numarası elle (v0.29):** Takım deposunda numara sütunu yok. Takıma çift tıklayınca (ya da Düzenle) takım penceresi Genel sekmesinde, Takım No alanı seçili açılır; numarayı yazın. Numara başka takımdaysa iki takımın takası sorulur. O takımı kullanan işlemler yeni numarayla devam eder.
- **Geri al / yinele ve kısayollar (v0.30):** Ctrl+Z geri al, Ctrl+Y yinele (işlem ekleme, düzenleme, silme, taşıma, kopyalama, takım deposu değişiklikleri). Del seçili işlemi soru sormadan siler, Ctrl+Z ile geri gelir. Programın tamamında kısayollar var (Ctrl+T takım deposu, Ctrl+E düzenle, Ctrl+D kopyala, Ctrl+Yukarı/Aşağı taşı, F5 hesapla, F9 NC kod, Alt+1..5 sekmeler...). Hepsi açıklamalarıyla soldaki Kısayollar sekmesinde (F1 ya da AYAR > Kısayol Tuşları).
- **Tezgah simülasyonu (v0.40):** Simülasyon çubuğundaki *Tezgah* düğmesiyle Wellon VMC 1160 tezgahı (tabla, kızak, kolon, Z kafası, iş mili burnu, mengene, takım magazini, pano) takım yoluyla birlikte hareket eder: tabla X'te, kızak Y'de, kafa Z'de. Tutucu Akko Makina ABT40 ER ölçüleriyle (BD, LB, LPR tablosu; flanş V kanalı, kama kanalları, ER somunu) çizilir ve iş mili dönerken kesici helisli şeritleriyle döner. Tutucu / iş mili burnu / kafa ile mengene ve tabla çarpışması ve X, Y, Z strok aşımı çubukta kırmızı yazılır, simülasyon sonucu raporunda da listelenir.
- **STEP ve IGES (v0.31):** Model Aç artık STL'in yanında STEP (.step .stp) ve IGES (.igs .iges) açar. Gerçek yüzeyler programda ve .fcam projesinde saklanır; Modeli Kaydet STEP yazar (IGES ise STEP'e çevrilir). Nesne yakalama yay/delik merkezlerini, kenar uçlarını ve çeyrekleri tam değerinden yakalar. Unsur bulma, işlemler ve simülasyon STEP parçada da çalışır. Kurulumda STEP/IGES için 'Birlikte aç' seçeneği var.
- **Hızlı hesap (v0.33):** 3D stratejiler 20-80 kat daha hızlı (150x80 mm kalıp plakası STEP: Z-sabit 98 sn → 2 sn, son kalem pasosu 258 sn → 3.5 sn, paralel 53 sn → 2 sn). Takım yolları eskisiyle birebir aynı. Z-sabit seviyeleri tüm işlemci çekirdeklerinde hesaplanır.
- **Hızlı hesap ve kaba düzeltmeleri (v0.43):** STEP parçada Z-sabit ve Yüzey formu 10 kattan fazla hızlı (örnek STEP kalıp: Z-sabit 85 sn → 4.5 sn, Yüzey formu 57 sn → 5 sn, tüm işlemler 158 sn → 21 sn; takım yolu µm düzeyinde aynı). Aynı takım ve payla CL haritası yeniden hesaplanmaz; köşe temizleme tüm çekirdeklerde. Z-seviye kaba: *Forma göre* halkalar parçanın formundan çıkar (maçada takım havadan girer, dıştan parçaya doğru keser; ham parça kenarında çift / havada paso yok), *Paralel* taramaya duvar pasosu eklendi (duvarda yan paso kadar malzeme kalmıyordu), havada kalan pasolar kesilmez, düz alan algılama varsayılan açık. Test parçalarına *Maça* eklendi.
- **Çalışma düzeni (v0.44):** Açılışta başlangıç ekranı (Freze/Torna, model, proje, DXF/DWG, test parçası; son kullanılan dosyalar ve klasörler; DOSYA > Başlangıç ile geri dönülür). Kütük *Dörtgen* ya da *Silindir* (çap 0 = otomatik); silindir kütük simülasyonda, kaba ve yüzey işlemede dikkate alınır. *Katmanlar* paneli (parça, kütük, çizim, G54, unsur tipleri, takım takım yollar; gizle/göster). AYAR > *Pencereler* menüsünden tüm paneller açılıp kapanır, varsayılan düzene dönülür. Altta *Bilgi Penceresi* (durum mesajları saatli) ve *Takip* (seçilen noktanın ya da simülasyonda takım ucunun G54'e göre X Y Z'si).
- **İşlemeyi dönüştür (v0.45):** İŞLEME > *İşlemeyi Dönüştür* ya da işleme sağ tık > *Taşı / Döndür / Aynala*: seçili işlemin takım yolu kopya sayısı kadar X Y Z adımıyla taşınır, merkez etrafında açı adımıyla döndürülür ya da X / Y eksenine göre aynalanır (asıl yol isteğe bağlı). Kopyalar arasında güvenli yükseklikten geçilir; delik çevrimlerinde delik noktaları çoğalır. Ayar işlemde saklanır, her hesapta yeniden uygulanır.
- **Freze ayrıntıları (v0.46):** Paralel ve Sabit aralıklı pencerelerinde *Delikleri Kapat* (Kontrol sekmesi; en büyük delik çapı): tanınan delikler ağzından kapatılır, takım deliğe inmeden üstünden geçer. Diş frezelemede *Ağız sayısı* (çok ağızlı diş: her ağız 360/n kaydırılmış helis). Köşe temizlemede Kütük Tipi *Önceki takımın bıraktığı* seçilince köşe çizgisi önceki (büyük) takıma göre bulunur ve küçük takım aradaki bandı dıştan içe pasolarla alır.
- **Simülasyon araçları (v0.47):** Simülasyon çubuğunun ikinci satırında *Önceki işlem / Sonraki işlem* ve *İşlem sonunda dur* (işlem işlem oynatma), *Kesit* (X / Y / Z düzlemi, konum kaydırıcısı, Ters) ve *Hareketler* paneli: güncel işlemin hareketleri G54'e göre (tip, X Y Z, ilerleme %, uzunluk), oynatmayla birlikte ilerler, satıra tıklayınca o harekete gidilir. Sonuçta yeşil / kırmızı / mavi karşılaştırma renkleri önceki gibi.
- **Torna kanal dalma sırası (v0.48):** Kaba kanalda *Dalma Sırası*: Sağdan sola, Ortadan iki yana ya da Ada bırak (önce atlayarak dalar, aradaki adaları sonra alır; uca yan yük binmez). Sıra değişince G75 yerine açık yol yazılır.
- **4. eksen (v0.49):** Ayar paneli > Kütük'te *4. eksen döner tabla (A, X etrafında)* ve eksen merkezi (otomatik = kütük merkezi). İşleme sağ tık ya da İŞLEME > *4. Eksen (A)*: *Endeksli* (parça A açısına döner, işlem o yüzde 3 eksen hesaplanır) ya da *Silindire sarma* (çizimin Y'si verilen çaptaki çevreye sarılır, X + A + Z ile yazılır). M80 postunda A ekseni: dönmeden önce G91 G28 Z0, program sonunda A0. G54 Y0 Z0 döner eksen merkezinde olmalıdır. 4. eksen işlemleri Z-harita simülasyonunda atlanır, takım yolu parça üzerinde gösterilir.
- **Tel erozyon (v0.50):** İŞLEME > *Tel Erozyon*. Açık DXF/DWG çizimindeki kapalı konturlar ve daireler telle kesilir: matris/delik (iç) ya da zımba (dış), kesim yönü, giriş uzunluğu, daire giriş açısı. Konturlar sıfırdan başlayarak en yakın sırayla kesilir; pencerede önizleme (başlangıç delikleri, girişler, sıra) ve NC metni görünür. Postlar Furkan'ın örnek programlarına birebir uyar: **Sodick VZ300L** (C000/C001 koşul satırları, H000/H001, TP/TN, T90/T91/T94/T84/T85, saat yönünde + G42) ve **Mitsubishi FX30** (H1, G92 başlangıç, E koşul + F, M20/M90 – M21/M91, Z1/Z2/Z5, saatin tersine + G41, süre tahmini). Koordinatlar çizimin sıfırına göredir. **Çok pasolu kesim:** Koşullar sekmesinde paso tablosu (1 = kaba, sonrakiler bitirme; Sodick C/H, Mitsubishi E/F/H), kaba pasodan sonra isteğe bağlı M00 (göbek alma). **Koşul tablosu:** *Veritabanını Aktar (.mdb)* tezgahın kesme koşulu veritabanını (Sodick.mdb / Mitsubishi.mdb) 32 bit Jet ile bir kopyasından okuyup yerel CSV'ye çevirir (asıl dosyaya dokunmaz, veriler FurCam'e gömülmez); sonra tablo (Sodick VL varsayılan, VZ de seçilebilir; Mitsubishi FXG varsayılan), malzeme, tel (varsayılan 0,25), kalınlık ve reçete seçilip *Reçeteyi Uygula* ile pasolar dolar. Kaydı olmayan birleşim seçilemez. *Ofset düzeltmesi* tüm pasoların ofsetine tezgaha özel ekleme yapar (varsayılan 0: ofsetler tablodan aynen alınır).
- **Tel erozyon v0.99:** Her kontur kendi kesim tipini, yönünü, pasolarını, koşulunu, girişini, bağını ve açısını taşıyabilir (Kesim > *Konturlar*, çift tık; *Aynı ölçüdekilere uygula*). *Paso sırası*: önce bütün kabalar, sonra göbek ayırma, sonra bütün ince pasolar; satır sürükleme ve zaman çizelgesi. *Başlangıç delikleri* listesi (çizimden tanıma, DXF / CSV çıktısı). İnce pasolar gidiş dönüş, açık çizgide ofsetli kesim. Mitsubishi'de konik açı hareket satırında (`G01 G41 X Y A1. H1`; eski G51 / G52 A Koşullar'dan seçilir), Sodick 4 eksen G141 / G142 ve `alt : üst` satırları (eski G74 U V seçilebilir). Tek pasolu göbekten sonra da M00. Tezgahta denenmedi.
- **Tel erozyon v0.59:** Kesim tipi *Dişi* (matris / delik, ofsetli), *Erkek* (zımba, ofsetli) ya da *Çizgi üstü*: tele ofset verilmez (G40), tel merkezi tam çizginin üstünden gider; açık çizgiler de kesilir (uçlardan giriş uzunluğu kadar taşar), tek paso. **STL okuma:** parçanın alt ve üst yüzündeki kesit alınır, alt kesit kesilir; dik daire delikler daire olarak tanınır. **Açılı kesim:** *Sabit açı* (konik, G51 / G52 A; pozitif açı = şekil alttan geniş, çıkışta G50) ve *4 eksen üst / alt farklı profil* (XYUV): STL'de üst kesiti alttan farklı konturlar alt ve üst profil eşlenerek (köşeler korunur) X Y + U V satırlarıyla yazılır; Sodick'te G74 / G75. U V fark (üst − alt) ya da üst koordinat. 4 eksen satır biçimi tezgahta kuru denemeyle doğrulanmalı.
- **Tel erozyon ekleri (v0.51):** Giriş tipi *Doğru + teğet yay* (yarıçap ayarlı, kontura teğet çeyrek yay). *Pulsuz kesim*: verilen çaptan küçük matris deliklerinde göbek bırakılmaz, merkezden halka halka telafisiz boşaltılır, sonra kontur kesilir (göbek durması yazılmaz). Başlangıç deliği önizlemede konturun yanına tıklanarak seçilir (sağ tık geri alır). Kesim sırası: en yakın, çizim sırası ya da satır satır.
- **Türkçe harfli dosya adları (v0.33):** SolidWorks'ten kaydedilen "Parça1.step" / ".igs" gibi adında veya klasöründe Türkçe harf (ç, ğ, ı, ö, ş, ü) olan STEP/IGES dosyaları artık açılır.
- **Hesaplar gerçek yüzeyden (v0.32):** STEP/IGES parçada takım yolları üçgenlerden değil gerçek yüzeylerden hesaplanır: yükseklikler yüzeyin tam değeri, küre ve köşe radyuslu uç yüzeye tam değme noktasından oturur, Z-sabit konturları yüzeye tam yerleşir. Unsurlarda delik çapı / merkezi ve taban yükseklikleri yüzeyden kesinleşir. Ölçülen hata: paralel ve Z-sabit bitirmede 0.0000 mm (aynı parça üçgenle 0.0025 / 0.041 mm). STL parçalar eskisi gibi çalışır.
- 3D paralel bitirme: X veya Y yönünde, küre / köşe radyuslu takımla; isteğe bağlı yalnızca sığ alanlar
- 3D Z-sabit bitirme: dik duvarlarda sabit Z'de kontur, isteğe bağlı yalnızca dik alanlar (eğim sınırı ayarlanabilir)
- **3D adaptif kaba işleme (trokoidal):** takım her adımda önündeki malzemeyi ölçer ve radyal kavramayı (ae, varsayılan %10) sabit tutar; köşelerde yük artmaz. Kapalı bölgelere helisle, açık kenarlara ham parça dışından girer, temizlenmiş bölgede seviyede bağlantı yapar. Küçük kavrama sayesinde paso derinliği kesme boyuna kadar artırılabilir; ilerleme talaş incelmesine göre otomatik yükseltilir. Test parçalarında aynı paso derinliğindeki Z-seviye kabaya göre %50–70 daha kısa süre.
- 3D artık malzeme kaba işleme: önceki büyük takımın ulaşamadığı yerleri küçük takımla temizler
- 2D pah kırma: pah takımıyla kenar pahı (genişlik ve uç payı ayarlanabilir)
- **2D trokoidal kanal:** seçilen orta çizgi boyunca, takım çapından geniş kanalı küçük dairesel ilmeklerle ve sabit düşük kavramayla açar; girişte helis
- **Tutucu çarpışma kontrolü:** hesaplanan her yol, BT40 ER32 tutucu ve kalın sap ölçüleriyle modele karşı kontrol edilir; gerekirse "taşma boyu en az X mm olmalı" uyarısı verilir
- **Süre tahmini:** ivmelenme ve köşelerde yavaşlama, hızlı hareket ve takım değişimi dahil; bilgi panelinde işlem ve toplam program süresi
- **Makine stroğu kontrolü:** ham parçanın yanında, G-code kaydederken takım yollarının X/Y/Z yayılımı ve en uzun takım da kontrol edilir
- Hesaplar arka planda yapılır: uzun hesaplarda ilerleme penceresi açılır, İptal ile durdurulabilir
- Takım yolu önizleme (mavi kesme, kırmızı hızlı hareket, sarı dalış), süre tahmini, takım boyu uyarısı
- **Simülasyon** (Simülasyon menüsü, Ctrl+R): malzeme kaldırma, renkli sonuç (yeşil tamam, kırmızı oyma, mavi kalan malzeme), G00 ile malzemeye çarpma, sap ve tutucu çarpma kontrolü. Hesap arka planda yapılır: ilerleme çubuğu gösterilir, İptal ile durdurulabilir.
- **Fotoğraftan kabartma** (DOSYA > Fotoğraftan Kabartma, v0.15): JPG/PNG fotoğrafı gri tonlarına göre kabartma modeline çevirir (açık yer yüksek, koyu yer derin). Genişlik, derinlik, taban, çerçeve, gama, yumuşatma ayarlanır; önizleme anında güncellenir. İki hazır yöntem: küre uçla paralel bitirme (isteğe bağlı Z-seviye kaba ve çapraz paso) veya V uçla foto gravür (değişken derinlikte çizgiler). V uçlu gravür takımı artık 3D işlemlerde ve simülasyonda gerçek koni profiliyle hesaplanır.
- **Mitsubishi M80 G-code** (Dosya > G-code kaydet, Ctrl+G): takım değişimi, G43 boy telafisi, M08, delik çevrimleri, G28 dönüş

## FurCam Torna (v0.34, ayrı program v0.37, v0.38, v0.39)

### v0.72: yalnız seçilen Z aralığını işleme

- Strateji penceresi, Kesme sayfası: **Yalnız seçilen aralığı işle** açılınca başlangıç Z, işlenecek boy ve bitiş Z girilir ya da resimdeki sınırlar sürüklenir. Takım yolu, çevrimler ve NC kod bu aralıkta kalır; NC'de `(YALNIZ Z0. / Z-20. ARASI)` yazar. Kapalıyken yol değişmez.
- Kaba, finish, düz, dalgaformu, kaba profil, dış / iç kanal, diş, delik, alından ve yandan frezede vardır. Alın tornalama, kesme ve radyal delik tek Z'de çalışır; punta, C eksenel delik ve alın kanalında boyu derinlik ayarı belirler.
- Aralık dolu malzemenin ortasında başlarsa takım ucun açısı kadar dalar: giriş konik kalır, program uyarır. Tezgahta denenmedi.

### v0.65: kesme kateriyle çubuk çekme (seri)

- **Kesme > Çubuk Çekme:** kater parçanın arkasına girer (varsayılan 2,5 mm), ayna durur ve açılır (M11), kater çubuğu Z0.5'e çeker, ayna kapanır (M10), devir verilir ve kesme biter. Program `WHILE[#101LE#100]DO1` ile adet kadar döner. Kesme programın son işlemi olmalı.
- Beklemeler (M05, ayna aç, ayna kapa, devir) ayrı ayrı ayarlanır; 0 ise G04 yazılmaz. Son parçada çekme seçilebilir.
- Tezgah ekranındaki sayaç: `#3901` biten parça, `#3902` istenen adet. M30 da sayıyorsa (parametre 6700 bit 0 = 0) son parçayı M30 sayar.
- **Ölçü Köşesi (Z):** kesme kateri sol ya da sağ köşeden sıfırlanabilir, NC'deki Z buna göre yazılır.
- **Takım değişimi:** Tezgah ayarlarında `G28 U0.` / `G28 W0.` alt alta ya da `G28 U0. W0.` yan yana seçilir.
- Simülasyon çekme hareketini göstermez. Tezgahta denenmedi: ilk parça tek blok.

### v0.39: C ekseni freze (alından G12.1, yandan C bölüntülü / G07.1)

- **Unsur Bul** STEP modelden alın ve yan freze unsurlarını bulur: alın konturu (altıgen, anahtar ağzı), alın cebi, yan cep / kama kanalı. Cep içinden geçen profil kesiti artık "eksen deliği" sayılmaz; yarım silindir cep uçları delik sayılmaz.
- **Alından Freze (G12.1):** kutupsal enterpolasyonla X (çap) ve C (mm) aynı anda; Z kademeleri, kontura paralel pasolar, açık konturda dıştan içe. G12.1 içinde G00 yazılmaz (boşta G01 F3000, Seçenekler: `polarRapidFeed`).
- **Yandan Freze:** varsayılan C bölüntülü (her pasoda C fren M68, X / Z ile kesim, takım gövdesi parçaya göre tam denetlenir); seçenek G07.1 silindirik enterpolasyon (C açılmış silindirde mm). Y ekseni olmadığı için takım çapından geniş düz tabanda tarak payı uyarısı verilir.
- NC: T, M05, G28 H0., M67 (fren çöz), G98 (mm/dk), G97 S M13 ... M15, M68, G99.
- Takım deposu: standart tahrikli parmak frezeler (eksenel Ø3-16, radyal Ø3-12); eski kayıtlı depolara bir kez eklenir. Takım penceresinde "Tahrikli Takım Tipi: Matkap / Parmak freze" ve kesme boyu.
- Simülasyonda tahrikli takım katı model olarak döner (kütükte freze talaşı henüz gösterilmez).
- **Tezgah simülasyonu (v0.40):** 3D simülasyonda *Tezgah* düğmesiyle SMEC SL2500BM: ayna (3 çene) döner, eğik yataktaki taret (12 istasyon) tüm kalemleriyle (dış kalemler, baralar, matkaplar, tahrikli takımlar, Akko / ISO ölçüleri) takımla hareket eder. C ekseni işlemlerinde ayna C açısına döner (C değeri çubukta yazılır), tahrikli takım döner. Kesici uç / kalem tutucu / taret ile ayna çarpışması çubukta kırmızı gösterilir. Oynatma ara kayıtla ileri sarılır, büyük programlarda kaydırıcı hızlıdır.
- **Taret bağlama blokları (v0.41):** Eksenel tutucular (tahrikli eksenel takım, matkap, bara) diskin önündeki eksenel blokta oturur: ER somunu blok ön yüzünde, gövde blok içinde. Radyal tahrikli takımın gövdesi radyal blokta, somunu blok alt yüzünde. Boştaki tahrikli takımların kesicileri de çizilir; blok ile ayna çarpışması da denetlenir.

### v0.38: aynı takım tek blok, delme çevrimleri, Freze düzeninde arayüz

- **İşlem ağacı Freze gibi**: önce *Takım Seç* (İŞLEME şeridi veya İşlem panelindeki *Takım* menüsü), eklenen işlemler (alın, kaba tornalama ...) o takımın altına sırayla gelir; yeni takım çağrılınca *Takımdeğiştir* satırı ve yeni takım düğümü açılır. Takım düğümüne tıklamak o takımı seçer.
- **G54**: NC programın ilk kod satırı `G54 G21 G40 G97 G99 G18` (Tezgah ayarında G54..G59 seçilebilir).
- **Gerçek ölçülü tutucular**: SL2500BM'de dış kalemler 25x25 kare saplı, iç kalemler (bara) yuvarlak saplı. Ölçüler ISO tutucu kodundan çıkarılır (PCLNR 2525M12 → 25x25, l1 150, f 32; S20S → Ø20, l1 250) ve takım penceresinin *Diğer* sekmesinden değiştirilebilir. Tutucular takım deposunda, 2D ve 3D simülasyonda çizilir.
- **Takım deposu Freze düzeninde**: Torna / Delik / Tahrikli sekmeleri, sağda Araçlar (Görünüm, Oluştur, Düzenle, Sil, Kopyala), Görsel (ölçülü tutucu resmi), Filtre; altta tip simgeleri, İnç / Milimetre, Seçenekler, Yazdır (PDF), Seç, İptal, Yardım.

- **Aynı takım tek blokta:** art arda gelen işlemler aynı takımı kullanıyorsa NC kodda arada takım değişimi, G28 (limite dönüş) ve M01 yazılmaz. Takım güvenli noktada (dış: kütük çapı dışı, iç: delik ortası, alın önü) kalıp sonraki işleme geçer; devir değişmediyse G97 de tekrar yazılmaz.
- **Delme çevrimleri:** Delik işleminde Delme Çevrimi seçimi: G74 gagalama (talaş kırma), G83 gagalama (her pasoda delikten çıkar, Q), G83 tek dalış (P dipte bekleme), G81 delme, G01 açık yol. G83 / G81 sonrası G80.
- **Tek devir, tek ilerleme:** işlem penceresinde devir yalnız Devir (G97) alanından girilir (yanında kesme hızı karşılığı yazar); Kesme Hızı ve En Yüksek Devir alanları kalktı, sınır tezgah ayarındaki iş mili en yüksek devri. İlerleme yalnız İlerleme (mm/tur); İlerleme Yüzdesi kalktı (eski projelerde ilerlemeye katılır).
- **Torna Çevrimi menüsü:** çalışmayan Dengeli / Aynalı (ikinci taret) 4 strateji silindi.
- **Kısmi işleme kaldırıldı:** hiçbir strateji ve NC kodu Z / çap sınırından etkilenmez (eski projelerdeki sınır yok sayılır). Unsurdan eklenen kanal işlemi o kanalın ölçüleriyle (elle kanal) gelir.
- **İç kaba alından:** Kontrol > Kesim Yönü = Alından seçilince iç kaba her Z seviyesinde ön delikten profile kadar +X yönünde keser.
- **Arayüz FurCam Freze ile aynı düzende:** şerit sekmeleri DOSYA, AYAR, UNSURLAR, İŞLEME, NC KOD; solda sekmeli paneller Ayar / Unsurlar / İşlem / Takımlar / NC Kod (alt sekmeler, başlıklı, taşınabilir); şerit sekmesi değişince ilgili panel öne gelir; üstte hızlı erişim çubuğu; NC kod solda.

### v0.37: ayrı program ve .tcam proje dosyası

- Torna artık ayrı bir program: **FurCam Torna**. Şeritte yalnız DOSYA ve TORNA sekmeleri var; FurCam Freze'de torna ile ilgili bir şey yok.
- **.tcam proje dosyası** (DOSYA > Projeyi Kaydet, Ctrl+S): parça modeli (STEP / IGES aslı gömülü, STL üçgenleri) veya DXF / DWG çizimi, kütük, ayar (eksen, sıfırlama, döndürme, malzeme), taretteki takımlar, tüm işlemler ve ayarları, hesaplanmış takım yolları ve NC çevrim bilgileri, unsur bulma ayarları ve bulunan unsurlar, tezgah / post ayarları, NC kodu ve görünüm (sekme, 2D / 3D, seçili işlem). Açınca yeniden hesaplamadan aynı takım yolları ve NC kodu gelir.
- Yeni (Ctrl+N), Proje Aç (Ctrl+O), Farklı Kaydet (Ctrl+Shift+S), Model Aç (Ctrl+M), Çizim Aç (Ctrl+I), NC Kodu Kaydet (Ctrl+G), Hesapla (F5), Simüle Et (Ctrl+R). Kapatırken kaydedilmemiş değişiklik sorulur.
- Eski FurCAM'de torna işi içeren `.fcam` dosyası FurCam Torna'da Proje Aç ile açılabilir; sonra `.tcam` olarak kaydedin.

Ekran: SMEC SL2500BM, Fanuc 0i-TF Plus.

- **Parça:** STEP / IGES / STL modelden dönme ekseni otomatik bulunur ve profil (dış + iç / delik) çıkarılır. DXF / DWG çizimden de olur: yarım profil (eksen Y = 0 veya alt kenar) ya da tam kesit, alın sağda. DWG için ücretsiz ODA File Converter kurulu olmalı (FurCAM kendisi bulur).
- **Kütük:** çap, boy, alın payı, boru iç çapı, aynada bağlama boyu. "Parçaya göre kütük" düğmesi.
- **Taret:** 12 istasyonluk örnek takım listesi (CNMG / DNMG, kanal, diş, kesme, matkap, punta, bara, tahrikli takımlar). Uç şekli ve yaklaşma açısından kopyalama inme açısı hesaplanır.
- **Stratejiler:** alın tornalama, dış / iç kaba (isteğe bağlı G71 Tip I / II), dış / iç bitirme (uç radyusu telafisi CAM'de, hayali uç noktası yazılır), dış / iç kanal (profildeki kanallar otomatik bulunur), kesme, dış / iç diş (G76), delme (G74), punta, C ekseniyle alından ve yandan delik (M13 / M15, fren M68 / M67).
- **Simülasyon:** 2D talaş kaldırma, oynatma çubuğu; hızlı harekette malzemeye çarpma ve parçaya dalma uyarıları.
- **NC:** Fanuc 0i-TF Plus (G-kod sistemi A, tüm işlemlerde G97 sabit devir, G99), takım değişiminde G28 U0. / G28 W0. Ofset sayfasında uç radyusu R ve T sıfır olmalı.

### v0.36.1: Çıkış uzunluğu

- Torna Yaklaşma/Bağlantı sekmesinde Çıkış bölümüne Uzunluk alanı eklendi (tüm profil tornalama stratejileri: dış/iç kaba ve bitirme, dalgaformu, kaba profil). Açı 0 profil yönünde, 90 profilden dik uzaklaşır; uzunluk 0 ise çıkış hareketi yok. Eski projelerde çıkış uzunluğu giriş uzunluğundan alınır.
- Alın tornalama, düz tornalama, kaba/finish kanal (dış/iç), yan kanal ve kesmeye de Giriş/Çıkış (açı + uzunluk) eklendi: işlemin ilk kesimine girişte ve son kesimden çıkışta ilerlemede. Kesim malzemeye dalarak bitiyorsa (kanal, kesme) çıkış aynı çizgiden geri yapılır. Çevrim (G90/G94/G75/G74) açıkken uygulanmaz, uyarı verir. Diş ve delme işlemlerinde yoktur.

### v0.36: 3D torna görünümü, Ayar paneli, Unsur Bul

- **3D görünüm:** STEP parçası gölgeli katı olarak (2D Kesit / 3D düğmeleri), sol altta X / Z eksen işareti, 3 çeneli ayna, kütük tel kafesi, takım yolları; simülasyonda kalan malzeme 3D. Görünümler: İzometrik, Ön (X–Z), Üst, Alın.
- **Ayar paneli (Parça sekmesi):** Ortam (Frezeleme / Tornalama), Tezgah Tipi, Malzeme (yeni işlemlerde kesme hızı), Sıfırlama (Z0: Parça / Kütük, Ön / Arka; NC'deki tüm Z'ler buna göre), Taşı / Dön (parçayı Z'de taşı, X veya iş mili ekseni etrafında döndür), Radyal Eksene Paralel Yüzey (3D'de yüzey tıkla), Parçayı Ters Çevir.
- **Unsur Bul:** Torna / Freze / Seçenekler sekmeleri ve Torna Seçenekleri. Torna profili, ön / arka yüzey, kanallar, diş (standart metrik çaptan tahmini), iç çap profili, eksen deliği, C ekseni eksenel / radyal delikleri (STEP silindir yüzeylerinden, eşit aralıklılar tek unsur). Unsurlar sekmesinde çift tık: önerilen işlem, sağ tık: diğer işlemler; işlem unsurun Z aralığı ve ölçüleriyle açılır.
- **Kesim Stratejileri:** Terskesimleri Yoksay (varsayılan açık: ters kesim / alt kesim işlenmez), Kesim Stratejisi (Tüm Pasola / Eşit Pasolarla), Strateji (Standart / Azalan Paso, Azalma, Minimum Paso), Çentikten Kaçın, Yana Kayma Düzeltmesi Olmasın.
- **İç kaba, delik delmeden:** alından X yönünde (zikzak veya tek yön) az az Z pasolarıyla.
- **Düzeltmeler:** iç işlemlerde (iç kanal, iç kaba / bitirme, iç diş) takım delikteyken X'te çıkmaz: önce delik ortasına, sonra Z ile dışarı. Devir tüm işlemlerde G97 (G50 / G96 yazılmaz).

### v0.35: takım deposu ve tüm torna çevrimleri (EdgeCAM düzeni)

- **Takım Deposu:** Torna / Delik / Tahrikli sekmeleri; Takım Tanımı, Sembol (C, D, V, W, T, S, R), Uç Radyusu, Kenar Uzunluğu, İç Teğet Çember, Kenar Açısı sütunları; alt sırada takım tipi filtre simgeleri; Oluştur / Düzenle / Sil / Kopyala, arama, İnç / Milimetre. ISO standart katalog (PCLNL, PDJNL, SVJBL, SVLBL, MWLNL, MTJNL, CSKPR, SRGCL, S..-PCLNR / SDUCR / SVUCR baralar, MGEHL kanal, eksenel (yan) kanal, SPB kesme, SER / SIR diş, matkap, U-drill, punta, tahrikli takımlar). ISO uç kodundan (ör. CNMG 120408) sembol, kenar ve radyus otomatik.
- **Torna Takımı penceresi:** depodan takım seçince açılır: Takım No, Ofset, Bağlama Tanımı, Grup Kodu, Kod No, Açıklama, Merkezçizgisi Yönü, Sembol, Uç Açısı, Kenar Uzunluğu, İç Teğet Çember, Kenar Açısı, Uç Radyusu, Birimler, Oryantasyon (Eksenel / Radyal / Ters Eksenel / Açı / Ters Radyal), Takım Yönü, İlerleme Tipi; 12 istasyonlu taret resminde seçilen istasyon.
- **Torna Çevrimi menüsü:** Delik, Düz Tornalama (G90 / G94), Kaba Tornalama (G71, alından G72), Dalgaformu Tornalama, Kaba Profil (G73), Kesme, Diş Profili (G32, konik / çok ağızlı), Finish Tornalama, Diş (G76), Kaba Kanal (G75), Finish Kanal, Yan Kaba Kanal (G74), Yan Finish Kanal. B Eksen Kontür, Dengeli ve Aynalı tornalama tezgahta B ekseni / ikinci taret olmadığından soluk.
- **Strateji pencereleri:** Genel (Çevrim Kullan, Paso Miktarı, Z / X Ofset, Sabit Ofset, Kesim Stratejileri, Kütük Seçenekleri, Radyus Telafisi: Telafi / Kontrol G41-G42 / Kapalı, İlerleme, Takım No, Devir), Yaklaşma/Bağlantı (Yaklaşma Tipi, İlerleme ve Dalma Yüzdesi, Giriş / Çıkış açı-uzunluk-yarıçap, Geri Çekilme açısı ve mesafesi, Profil Uzat, Bağlantı Tipi, Güvenlik Mesafesi), Kontrol (Takım Açısına Göre İşle, Takım Genişliğini Değiştir, Kesim Yönü, Gelişmiş Seçenekler, Kısmi İşleme). Her alan takım yoluna ve NC koduna işler.

## Yol haritası

1. **Faz 1 – Temel:** model, ham parça, G54, takım kütüphanesi (v0.1, tamamlandı)
2. **Faz 2 – İlk tam akış:** 2D/2.5D işlemler (yüzey, kontur, cep, delik, G83, G84), Z-seviye kaba işleme, paralel bitirme, Mitsubishi M80 post-processor (v0.2, tamamlandı)
3. **Faz 3 – Kalıp kalitesi:** Z-sabit bitirme, eğime göre alan ayırma, artık işleme, pah, malzeme kaldırma simülasyonu (v0.3, tamamlandı)
4. **Faz 4 – Verim ve güvenlik:** adaptif (trokoidal) kaba işleme, trokoidal kanal, tutucu çarpışma kontrolü ve taşma boyu önerisi, ivmeli süre tahmini, makine stroğu kontrolü, arka planda hesap (v0.4, tamamlandı)
5. **Unsur tanıma:** delik / cep / düz yüzey / boşluk bulma, seçili unsura programlama, otomatik delik programı (v0.5, tamamlandı)
6. **Strateji genişletme:** EdgeCAM benzeri tüm 3 eksen stratejiler, Ayar paneli, Unsur bul penceresi (v0.6, tamamlandı)
7. **Çok eksen:** 3+2, ardından 5 eksen

## Kaynaktan derleme (Windows)

1. [Qt 6.8](https://www.qt.io/download-qt-installer) (MSVC 2022 64-bit bileşeni), Visual Studio 2022 (C++ masaüstü) ve CMake kurun.
2. "x64 Native Tools Command Prompt for VS 2022" açın:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64
cmake --build build
ctest --test-dir build
build\FurCamFreze.exe --test 0
```

## Yeni sürüm yayınlama

Yeni sürümler otomatik yayınlanır: `CMakeLists.txt` içindeki `project(FurCAM VERSION x.y.z)` numarası artırılıp `main` dalına gönderildiğinde GitHub Actions Windows'ta derler, testleri çalıştırır ve `vX.Y.Z` sürümünü zip dosyasıyla birlikte Releases bölümüne yükler. Sürüm numarası değişmeyen gönderimler sadece derlenip test edilir.
