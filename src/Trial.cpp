#include "Trial.h"

#include <QRegularExpression>
#include <QSettings>
#include <algorithm>

namespace trial {
namespace {

QString key(const QString &id) { return QStringLiteral("deneme/") + id; }
QString lines(const QStringList &l) { return l.join(QLatin1Char('\n')) + QLatin1Char('\n'); }

// Freze: takım en üstte kalır, Z'ye hiç inilmez (ters açı denemesi üstten 20 mm iner)
QString mill(int number, const QString &title, const Machine &m, const QStringList &body, const QStringList &sub = {}, bool turning = false) {
    QStringList l{QStringLiteral("%"), QStringLiteral("O%1 (FURCAM DENEME - %2)").arg(number).arg(title), turning ? QStringLiteral("(TABLA BOS, IS MILI DONER)") : QStringLiteral("(TABLA BOS, IS MILI DONMEZ)"),
                  QStringLiteral("G21 G49 G80 G90 G40"), QStringLiteral("M5"), QStringLiteral("G28 G91 Z0"), QStringLiteral("G90 G94 G17"), QStringLiteral("G%1").arg(m.wcs)};
    l << body << QStringLiteral("M30");
    if (!sub.isEmpty()) l << QString() << sub;
    return lines(l << QStringLiteral("%"));
}
const QStringList kSquare{QStringLiteral("N8001 (KARE 20 X 20)"), QStringLiteral("G1 X20. F1000"), QStringLiteral("Y20."), QStringLiteral("X0."), QStringLiteral("Y0."), QStringLiteral("M99")};

// Torna: ayna boş, bütün hareketler Z30'un önünde
QString turn(int number, const QString &title, const Machine &m, const QStringList &body) {
    const lathe::PostSettings &s = m.lathe;
    const QStringList home = s.g28OneLine ? QStringList{QStringLiteral("G28 U0. W0.")} : QStringList{QStringLiteral("G28 U0."), QStringLiteral("G28 W0.")};
    const QString t = QStringLiteral("%1").arg(m.station, 2, 10, QLatin1Char('0'));
    QStringList l{QStringLiteral("%"), QStringLiteral("O%1 (FURCAM DENEME - %2)").arg(number).arg(title), QStringLiteral("(AYNA BOS, Z30 GERISINE GIRMEZ)"),
                  QStringLiteral("G%1 G21 G40 G97 G99 G18").arg(std::clamp(s.workOffset, 54, 59))};
    l << home << QStringLiteral("T%1%1").arg(t) << QStringLiteral("M05") << body << home << QStringLiteral("M05") << QStringLiteral("M30") << QStringLiteral("%");
    return lines(l);
}
// Tahrikli takım başı ve sonu
QStringList live(const Machine &m, bool freeC, int rpm, const QStringList &body) {
    const lathe::PostSettings &s = m.lathe;
    QStringList l;
    if (!s.cAxisOn.isEmpty()) l << s.cAxisOn;
    l << QStringLiteral("G28 H0.");
    if (freeC) l << QStringLiteral("M67 (C FREN COZ)");
    l << QStringLiteral("G98") << QStringLiteral("G97 S%1 M%2").arg(rpm).arg(s.liveDir) << body << QStringLiteral("M15");
    if (freeC) l << QStringLiteral("M68 (C FREN)");
    if (!s.cAxisOff.isEmpty()) l << s.cAxisOff;
    return l << QStringLiteral("G99");
}

Polyline2D square(double x, double side, double upperInset = 0) {
    Polyline2D p;
    p.closed = true;
    p.pts = {{x, 0}, {x + side, 0}, {x + side, side}, {x, side}};
    const double i = upperInset;
    if (i > 0) p.upper = {{x + i, i}, {x + side - i, i}, {x + side - i, side - i}, {x + i, side - i}};
    return p;
}

QString wireCode(const QString &id, const Machine &m) {
    wire::Settings s = m.wire;
    s.kind = wire::CutKind::Die;
    s.leadLen = 3;
    s.leadArc = false;
    s.noCore = false;
    s.order = 1;
    s.tabs = false;
    s.axes = wire::Axes::Two;
    s.stopForCore = true;
    s.alternate = false;
    s.sequence = wire::Sequence::ByContour;
    s.own.clear();
    s.roles.clear();
    s.entries.clear();
    s.corner = 0;
    s.bsa = false;
    s.tiltCut = 0;
    for (wire::Pass &p : s.skims) p.tilt = 0;
    s.clamps.clear();
    s.manual.clear();
    for (auto &p : s.phaseOrder) p.clear();
    Drawing2D d;
    if (id == QLatin1String("tel-bag")) {
        s.tabs = true;
        s.tabLen = 2;
        s.programName = QStringLiteral("DENEME1");
        d.items = {square(0, 10), square(20, 10)};
    } else if (id == QLatin1String("tel-sira")) {
        s.sequence = wire::Sequence::Phases;
        s.tabs = true;
        s.tabLen = 2;
        s.alternate = true;
        while (s.skims.size() < 2) s.skims.push_back(s.skims.empty() ? wire::Pass{s.condCut, s.eCode, s.feed, s.offCut} : s.skims.back());
        s.programName = QStringLiteral("DENEME6");
        d.items = {square(0, 10), square(20, 10)};
    } else if (id == QLatin1String("tel-agiz")) {
        s.axes = wire::Axes::Step;
        s.taperAngle = 1;
        s.landLen = std::min(5.0, wire::partThickness(s) / 2);
        s.landBottom = false;
        wire::setStepPlanes(s);
        s.programName = QStringLiteral("DENEME4");
        d.items = {square(0, 10)};
    } else if (id == QLatin1String("tel-devam")) {
        s.programName = QStringLiteral("DENEME5");
        d.items = {square(0, 10), square(20, 10)};
        const wire::Resume r = wire::resume(wire::plan(d, s), s, {0, 22});
        return wire::post(r.cuts, s, nullptr, &r.program, QStringLiteral("DEVAM"));
    } else if (id == QLatin1String("tel-kose")) {  // yalnız Sodick
        if (s.machine != wire::Machine::Sodick) s = wire::defaults(wire::Machine::Sodick);
        s.leadLen = 3;
        s.corner = m.wire.corner > 0 ? m.wire.corner : 1;
        s.tiltCut = m.wire.tiltCut > 0 ? m.wire.tiltCut : 0.002;
        s.programName = QStringLiteral("DENEME7");
        d.items = {square(0, 10)};
    } else if (id == QLatin1String("tel-bsa")) {  // yalnız Sodick
        if (s.machine != wire::Machine::Sodick) s = wire::defaults(wire::Machine::Sodick);
        s.leadLen = 3;
        s.bsa = true;
        if (s.aic.isEmpty()) s.aic = QStringLiteral("0.1250,002.0,0.1650,0.0400,016.0,0011,0038,15,035");  // Furkan'ın 10X10 programı
        s.programName = QStringLiteral("DENEME8");
        d.items = {square(0, 10)};
    } else if (id == QLatin1String("tel-konik-a")) {
        s.axes = wire::Axes::Taper;
        s.taperAngle = 1;
        s.programName = QStringLiteral("DENEME2");
        d.items = {square(0, 10)};
    } else {
        s.axes = wire::Axes::Xyuv;
        s.programName = QStringLiteral("DENEME3");
        d.items = {square(0, 10, 0.5)};
    }
    return wire::post(wire::plan(d, s), s);
}

}  // namespace

const std::vector<Item> &items() {
    const QString top = QStringLiteral("Tabla boş olsun, iş sıfırı tablanın ortalarına yakın olsun."), single = QStringLiteral("İlk çalıştırmada tek satır (single block) ve düşük hızlı hareket kullan.");
    const QString chuck = QStringLiteral("Aynada parça ve çubuk olmasın."), zero = QStringLiteral("Z sıfırını ayna çenelerinden en az 100 mm öne al. Program Z30'un gerisine geçmez."),
                  dry = QStringLiteral("Tel takılı olmadan, güç ve su kapalı, kuru çalıştırmayla (dry run) dene. Tablada parça olmasın."),
                  room = QStringLiteral("Kılavuzların her yana en az 30 mm yolu açık olsun.");
    static const std::vector<Item> list{
        {QStringLiteral("coklu-g52"), Program::Mill, QStringLiteral("Çoklu parça: G52 ve M98 H"), QStringLiteral("İş sıfırını kaydırma ve program içindeki altprogramı çağırma. Takım en üstte kalır, yalnız X ve Y oynar."),
         {top, QStringLiteral("Sıfırdan X artıya 75 mm, Y artıya 25 mm yol açık olsun."), single},
         {QStringLiteral("Tabla 20 mm'lik bir kare çizer, 50 mm yana kayar, aynı kareyi yeniden çizer."), QStringLiteral("Sondaki durakta ekranda X0 Y0 yazar ve tabla ilk yerindedir."), QStringLiteral("Altprogram bulunamadı ya da G52 alarmı çıkmaz.")}},
        {QStringLiteral("coklu-g541"), Program::Mill, QStringLiteral("Çoklu parça: G54.1 P"), QStringLiteral("Ek iş sıfırlarına geçiş. Takım en üstte kalır, yalnız X ve Y oynar."),
         {top, QStringLiteral("Tezgahın ofset sayfasında G54.1 P1'e G54'ün değerlerini gir. P2'ye aynısını, X'i 50 mm fazla olarak gir."), QStringLiteral("Bu değerler boşken çalıştırma: tabla makine sıfırına gitmek ister."), single},
         {QStringLiteral("Tabla ilk yerinde bir kare çizer, 50 mm yanda ikinci kareyi çizer."), QStringLiteral("G54.1 için alarm çıkmaz (bazı tezgahlarda opsiyondur).")}},
        {QStringLiteral("ters-aci"), Program::Mill, QStringLiteral("Ters açı: yandan giriş ve çıkış"), QStringLiteral("T kanal ve lolipop frezesinin yandan girip yana çıkmadan kalkmaması. Takım en üstten 20 mm iner."),
         {top, QStringLiteral("İş milinin altında 100 mm boşluk, sıfırdan X eksiye 25 mm ve Y artıya 35 mm yol olsun. İş mili dönmez."), single},
         {QStringLiteral("Takım 20 mm iner, yana girer, 30 mm ilerler, önce yana çıkar, sonra kalkar."), QStringLiteral("Girişte ve çıkışta takım çapraz gitmez.")}},
        {QStringLiteral("dort-eksen"), Program::Mill, QStringLiteral("4. eksen: A dönüşü ve freni"), QStringLiteral("Endeksli dönüş, tabla freni ve X ile birlikte sürekli dönüş. Kodlar NC kod seçeneklerindeki ayarlardan gelir."),
         {QStringLiteral("Döner tablada parça ve ayna ayağı olmasın, A serbestçe dönebilsin."), QStringLiteral("İş sıfırından X artıya 30 mm yol açık olsun."), single},
         {QStringLiteral("A 0'dan 90 dereceye döner ve durur. Fren açıksa duyulur."), QStringLiteral("Sonra X 30 mm giderken A birlikte 180 dereceye döner."), QStringLiteral("Dönüş yönü simülasyondakiyle aynıdır, sonda A 0'a gelir.")}},
        {QStringLiteral("kilavuz-freze"), Program::Mill, QStringLiteral("Rijit kılavuz: G84 ve ,R1"), QStringLiteral("İş miliyle Z'nin birlikte çalışması ve F'nin diş adımı olarak okunması. S100, adım 1,5 mm. Takım en üstten 30 mm iner, boşta döner."),
         {top, QStringLiteral("İş milinde kısa bir takım olsun, altında en az 100 mm boşluk olsun."), QStringLiteral("Aynı deneme kılavuz takımıyla parçasız yapılabilir."), single},
         {QStringLiteral("Takım 10 mm hızlı iner. Sonra 20 mm'yi yaklaşık 8 saniyede iner, durur, ters döner ve aynı hızla kalkar."), QStringLiteral("Z hızla dalarsa ya da neredeyse hiç ilerlemezse F yanlış okunuyordur: durdur ve sorun olarak işaretle."), QStringLiteral("\",R1\" için alarm çıkmaz. Çıkarsa rijit kılavuz tezgahında kapalıdır.")}},
        {QStringLiteral("kilavuz-gaga"), Program::Mill, QStringLiteral("Gagalı kılavuz: G84 Q"), QStringLiteral("Kılavuzun 5'er mm girip talaş kırması. S100, adım 1,5 mm, toplam 20 mm, boşta."),
         {top, QStringLiteral("Tezgah parametresi #8018 (G84/G74 n) 0'dan büyük olsun, örneğin 0.5. 0 ise gagalama yapılmaz."), QStringLiteral("Önce rijit kılavuz denemesi (O1905) çalışmış olsun."), single},
         {QStringLiteral("Takım 20 mm'yi 4 seferde iner. Her 5 mm'de durur, ters dönüp biraz ya da R noktasına kadar geri çıkar, sonra devam eder."), QStringLiteral("Tek seferde inerse #8018 0'dır ya da tezgahında bu özellik kapalıdır: sorun olarak işaretle.")}},
        {QStringLiteral("kilavuz"), Program::Lathe, QStringLiteral("Eksende rijit kılavuz: M29 ve G84"), QStringLiteral("İş miliyle ilerlemenin birlikte çalışması. S100, adım 1 mm."),
         {chuck, zero, QStringLiteral("Seçtiğin istasyonda kısa bir takım olsun, ofseti girilmiş olsun."), single},
         {QStringLiteral("Takım 30 mm ilerler, iş mili durur, ters döner ve aynı hızla geri çıkar."), QStringLiteral("M29 için alarm çıkmaz. Çıkarsa tezgahının rijit kılavuz kodunu Tezgah Ayarı'na yaz.")}},
        {QStringLiteral("kilavuz-c"), Program::Lathe, QStringLiteral("Tahrikli kılavuz: G84 ve G88"), QStringLiteral("Tahrikli takımla alından ve yandan kılavuz."),
         {chuck, zero, QStringLiteral("Seçtiğin istasyonda tahrikli bir tutucu olsun. Program Ø60'ın içine girmez."), single},
         {QStringLiteral("Önce Z yönünde, sonra X yönünde 20 mm'lik kılavuz hareketi olur; her dipte tahrikli takım ters döner."), QStringLiteral("C ekseni yerinde kalır, fren kodları alarm vermez.")}},
        {QStringLiteral("kutupsal"), Program::Lathe, QStringLiteral("Alından freze: G12.1"), QStringLiteral("Kutupsal enterpolasyon. X ve C birlikte düz çizgi çizer."),
         {chuck, zero, QStringLiteral("Seçtiğin istasyonda tahrikli bir tutucu olsun."), single},
         {QStringLiteral("Takım alının önünde 20 x 20 mm kare çizer. Ayna yavaşça ileri geri döner."), QStringLiteral("G12.1 satırında alarm çıkmaz, G13.1'den sonra C normal çalışır.")}},
        {QStringLiteral("silindirik"), Program::Lathe, QStringLiteral("Yandan freze: G07.1"), QStringLiteral("Silindirik enterpolasyon. Z ve C birlikte çalışır."),
         {chuck, zero, QStringLiteral("Seçtiğin istasyonda yana bakan tahrikli bir tutucu olsun. Program Ø60'ın içine girmez."), single},
         {QStringLiteral("Z 20 mm geri gider, ayna 90 derece döner, Z öne gelir, ayna geri döner."), QStringLiteral("G07.1 satırlarında alarm çıkmaz.")}},
        {QStringLiteral("cubuk"), Program::Lathe, QStringLiteral("Çubuk çekme ve seri döngü"), QStringLiteral("Ayna aç / kapa sırası, bekleme süreleri, WHILE döngüsü ve ekrandaki parça sayacı. Üç tur döner."),
         {chuck, QStringLiteral("Ayna boşken açılıp kapanabiliyor olsun; tezgah izin vermiyorsa çeneye uygun kısa bir parça bağla."), QStringLiteral("Z sıfırını ayna çenelerinden en az 100 mm öne al."), single},
         {QStringLiteral("Her turda ayna döner, durur, açılır, takım Z yönünde 20 mm öne gider, ayna kapanır."), QStringLiteral("Ayna tam durmadan açılmaz. Açılıyorsa bekleme süresini büyüt."), QStringLiteral("Parça sayacı 3'ü gösterir ve program biter.")}},
        {QStringLiteral("poligon"), Program::Lathe, QStringLiteral("Poligon tornalama: M61 ve G51.2"), QStringLiteral("Poligon kafasının ana mille birlikte, iki katı hızla dönmesi. S100, kafa Ø150'nin içine girmez."),
         {chuck, zero, QStringLiteral("Seçtiğin istasyonda poligon kafası (ya da ekseni mile paralel bir tahrikli tutucu) olsun."), single},
         {QStringLiteral("Ayna 100 devirle, kafa 200 devirle döner. Kafaya bir işaret koy: ayna bir tur atarken kafa iki tur atmalı."), QStringLiteral("İkisi önden bakınca aynı yöne döner. Ters dönüyorsa işlem penceresinde \"Takım ters dönsün\" kutusunu işaretle."),
          QStringLiteral("M61, G51.2 ve M62 için alarm çıkmaz. Çıkarsa bu özellik tezgahında kapalıdır: sorun olarak işaretle.")}},
        {QStringLiteral("kama-vurma"), Program::Lathe, QStringLiteral("Kama kanalı vurma: kilitli C ile vuruş"), QStringLiteral("İş mili dururken C ekseninin frenlenmesi ve kalemin 4 m/dk ile gidip gelmesi. Z60 ile Z35 arasında beş vuruş."),
         {chuck, zero, QStringLiteral("Seçtiğin istasyonda bir bara ya da kama kalemi olsun, ofseti girilmiş olsun."), single},
         {QStringLiteral("C ekseni sıfıra gider ve kilitlenir, ayna elle dönmez."), QStringLiteral("Takım Z'de beş kez gidip gelir, her seferinde X 0,1 mm büyür. İş mili hiç dönmez."), QStringLiteral("İş mili dönmüyor alarmı çıkmaz.")}},
        {QStringLiteral("devir-dalga"), Program::Lathe, QStringLiteral("Devir dalgalandırma: M180 ve M181"), QStringLiteral("Sabit devirde dönerken devrin sürekli az az değişmesi. S600, takım yerinde durur."),
         {chuck, QStringLiteral("Çeneler S600 için uygun olsun, kapı kapalı olsun."), single},
         {QStringLiteral("M180'den sonra ekrandaki gerçek devir 600'ün altında ve üstünde gidip gelir."), QStringLiteral("M181'den sonra 600'de sabit kalır."), QStringLiteral("Devir değişmiyorsa oran parametresi 0 olabilir: sorun olarak işaretle.")}},
        {QStringLiteral("konik-dis"), Program::Lathe, QStringLiteral("Konik diş: G76 R"), QStringLiteral("Boru dişindeki R değerinin yönü. S200, adım 2 mm, Ø40'ın dışında ve Z40'ın önünde boşta."),
         {chuck, zero, QStringLiteral("Seçtiğin istasyonda dış diş kateri olsun, ofseti girilmiş olsun."), single},
         {QStringLiteral("Takım aynaya giderken X büyür (diş aynaya doğru kalınlaşır)."), QStringLiteral("X küçülüyorsa R'nin yönü terstir: sorun olarak işaretle."), QStringLiteral("Takım her pasodan sonra başa döner ve sonda Z80'e çıkar.")}},
        {QStringLiteral("tel-bag"), Program::Wire, QStringLiteral("Tutma bağı ve gece sırası"), QStringLiteral("20 mm arayla iki kare. Önce ikisi de bağa kadar, M00'dan sonra bağlar kesilir."),
         {dry, room, QStringLiteral("Kesim koşulları şu anki ayarlarından gelir.")},
         {QStringLiteral("İki kare de bağ yerine kadar çizilir, program durur."), QStringLiteral("Devam edince yalnız bağ yerleri kesilir, her bağdan sonra göbek için durur.")}},
        {QStringLiteral("tel-sira"), Program::Wire, QStringLiteral("Gece / gündüz paso sırası, gidiş dönüş"), QStringLiteral("20 mm arayla iki kare: önce iki kaba, sonra bağlar, sonra ince pasolar. İnce pasolar bir ileri bir geri."),
         {dry, room, QStringLiteral("Kesim koşulları şu anki ayarlarından gelir.")},
         {QStringLiteral("İki kare de bağa kadar çizilir, program durur, sonra yalnız bağlar kesilir."), QStringLiteral("İnce pasolarda tel her kareye bir kez takılır, ikinci tur öbür yöne döner."), QStringLiteral("Yön değişince G41 / G42 de değişir, alarm çıkmaz.")}},
        {QStringLiteral("tel-kose"), Program::Wire, QStringLiteral("Sodick: köşe stratejisi ve açı telafisi"), QStringLiteral("10 mm'lik karede G104 / G105 ve dik kesimin açı telafisi (G52, A0.002). Yalnız Sodick içindir."),
         {dry, room},
         {QStringLiteral("G104, G105 ve tek başına A satırlarında alarm çıkmaz."), QStringLiteral("Kare ölçüsünde çizilir, sonda U ve V sıfıra döner.")}},
        {QStringLiteral("tel-bsa"), Program::Wire, QStringLiteral("Sodick: BSA (tel aşınma telafisi)"), QStringLiteral("10 mm'lik karede QAIC ve G149G249. Yalnız Sodick içindir."),
         {dry, room},
         {QStringLiteral("QAIC ve G149G249 satırlarında alarm çıkmaz."), QStringLiteral("Tezgahın kendi yaptığı BSA'lı programla aynı çalışır.")}},
        {QStringLiteral("tel-konik-a"), Program::Wire, QStringLiteral("Konik kesim: 1 derece"), QStringLiteral("10 mm'lik karede sabit açı. Yazılışı şu anki Koşullar ayarından gelir."),
         {dry, room, QStringLiteral("Kılavuz ve parça yükseklikleri şu anki Koşullar ayarından gelir, tezgahındakiyle aynı olsun.")},
         {QStringLiteral("Girişte U ve V açılır, kare boyunca açık kalır, çıkışta sıfıra döner."), QStringLiteral("Tel eğimi şekli alttan geniş kesecek yöndedir. Mitsubishi'de öbür yana yatıyorsa Koşullar'da \"Konik A işareti ters\"i işaretle ve yeniden dene.")}},
        {QStringLiteral("tel-4eksen-g"), Program::Wire, QStringLiteral("4 eksen: alt ve üst farklı"), QStringLiteral("Altta 10 mm, üstte 9 mm kare. Yazılışı şu anki Koşullar ayarından gelir."),
         {dry, room, QStringLiteral("Kılavuz ve parça yükseklikleri şu anki Koşullar ayarından gelir, tezgahındakiyle aynı olsun.")},
         {QStringLiteral("U ve V köşelerde 0,5 mm değişir, çıkışta sıfıra döner."), QStringLiteral("Üst ve alt yolun yazıldığı satırlarda alarm çıkmaz. Çıkarsa Koşullar'da öbür \"4 eksen yazılışı\"nı dene.")}},
        {QStringLiteral("tel-agiz"), Program::Wire, QStringLiteral("Ağız düz, altı konik matris"), QStringLiteral("10 mm'lik kare: önce 1 derece konik boşluk, sonra dik ağız."),
         {dry, room, QStringLiteral("Kılavuz ve parça yükseklikleri şu anki Koşullar ayarından gelir, tezgahındakiyle aynı olsun.")},
         {QStringLiteral("İlk turda U ve V açık kalır, sonunda sıfıra döner ve program durur."), QStringLiteral("Sodick'te tel kesilip aynı delikten yeniden takılır, Mitsubishi'de kesilmez. Kare bir kez daha dik çizilir."), QStringLiteral("Tel eğimi şekli ağzın karşı tarafında geniş kesecek yöndedir.")}},
        {QStringLiteral("tel-devam"), Program::Wire, QStringLiteral("Kaldığı yerden devam"), QStringLiteral("10 mm'lik kare 22 mm kesilmiş sayılır: kalan kısım girişten ters yönde, sonra ikinci kare."),
         {dry, room, QStringLiteral("Mitsubishi'de tel, G92 satırındaki noktada dursun.")},
         {QStringLiteral("Tel girişten geriye doğru kalan 18 mm'yi çizer ve durur."), QStringLiteral("Telafi tarafı (G41 / G42) ilk pasoda normalin tersidir, alarm çıkmaz."), QStringLiteral("Sonra ikinci kare her zamanki yönde kesilir.")}},
    };
    return list;
}

std::vector<const Item *> items(Program p) {
    std::vector<const Item *> out;
    for (const Item &i : items())
        if (i.program == p) out.push_back(&i);
    return out;
}

const Item *find(const QString &id) {
    for (const Item &i : items())
        if (i.id == id) return &i;
    return nullptr;
}

QString code(const QString &id, const Machine &m) {
    const QString zero = QStringLiteral("G0 X0. Y0.");
    if (id == QLatin1String("coklu-g52"))
        return mill(1901, QStringLiteral("G52 VE M98 H"), m,
                    {QStringLiteral("G52 X0. Y0."), zero, QStringLiteral("M00 (EKRANDA X0 Y0, Z EN USTTE)"), QStringLiteral("M98 H8001 (PARCA 1)"), QStringLiteral("G52 X50. Y0."), zero,
                     QStringLiteral("M98 H8001 (PARCA 2)"), QStringLiteral("G52 X0. Y0."), zero, QStringLiteral("M00 (TABLA ILK YERINDE OLMALI)")},
                    kSquare);
    if (id == QLatin1String("coklu-g541"))
        return mill(1902, QStringLiteral("G54.1 P"), m,
                    {QStringLiteral("(ONCE G54.1 P1 VE P2 DEGERLERINI GIR)"), QStringLiteral("M00"), QStringLiteral("G54.1 P1"), zero, QStringLiteral("M98 H8001 (PARCA 1)"), QStringLiteral("G54.1 P2"), zero,
                     QStringLiteral("M98 H8001 (PARCA 2)"), QStringLiteral("G%1").arg(m.wcs)},
                    kSquare);
    if (id == QLatin1String("ters-aci"))
        return mill(1903, QStringLiteral("TERS ACI"), m,
                    {zero, QStringLiteral("M00 (ALTTA 100 MM BOSLUK OLMALI)"), QStringLiteral("G91"), QStringLiteral("G1 Z-20. F1000 (IN)"), QStringLiteral("X-20. (YANDAN GIR)"), QStringLiteral("Y30."),
                     QStringLiteral("X20. (YANA CIK)"), QStringLiteral("Z20. (KALK)"), QStringLiteral("G90")});
    if (id == QLatin1String("dort-eksen")) {
        QStringList b{zero};
        if (m.aClamp) b << m.aUnclampCode;
        b << QStringLiteral("G0 A0.") << QStringLiteral("M00 (A SERBEST DONEBILMELI)") << QStringLiteral("G0 A90.");
        if (m.aClamp) b << m.aClampCode;
        b << QStringLiteral("M00 (A90, YONU SIMULASYONLA KARSILASTIR)");
        if (m.aClamp) b << m.aUnclampCode;
        if (m.inverseTime) b << QStringLiteral("G93") << QStringLiteral("G1 X30. A180. F10.") << QStringLiteral("G94");
        else b << QStringLiteral("G1 X30. A180. F500");
        b << QStringLiteral("G0 A0.") << QStringLiteral("X0.");
        return mill(1904, QStringLiteral("4. EKSEN"), m, b);
    }
    if (id == QLatin1String("kilavuz-freze"))
        return mill(1905, QStringLiteral("G84 RIJIT KILAVUZ"), m,
                    {zero, QStringLiteral("M00 (ALTTA 100 MM BOSLUK OLMALI)"), QStringLiteral("S100 M3"), QStringLiteral("G91 G98 G84 X0. Y0. R-10. Z-20. F1.5 ,R1 (ADIM 1.5)"), QStringLiteral("G80"), QStringLiteral("G90"),
                     QStringLiteral("M5")},
                    {}, true);
    if (id == QLatin1String("kilavuz-gaga"))
        return mill(1906, QStringLiteral("GAGALI KILAVUZ G84 Q"), m,
                    {zero, QStringLiteral("M00 (ALTTA 100 MM BOSLUK OLMALI)"), QStringLiteral("S100 M3"), QStringLiteral("G91 G98 G84 X0. Y0. R-10. Z-20. Q5. F1.5 ,R1 (ADIM 1.5)"), QStringLiteral("G80"), QStringLiteral("G90"),
                     QStringLiteral("M5")},
                    {}, true);
    const lathe::PostSettings &s = m.lathe;
    auto tap = [](const QString &on) { return on.isEmpty() ? QStringList() : QStringList{on + QStringLiteral(" S100")}; };
    if (id == QLatin1String("kilavuz")) {
        QStringList b;
        if (s.tapM.isEmpty()) b << QStringLiteral("G97 S100 %1").arg(s.spindleCCW ? QStringLiteral("M04") : QStringLiteral("M03"));
        b << QStringLiteral("G00 X0. Z60.") << tap(s.tapM) << QStringLiteral("G84 X0. Z30. F1.") << QStringLiteral("G80") << QStringLiteral("G00 Z80.");
        return turn(1911, QStringLiteral("M29 VE G84"), m, b);
    }
    if (id == QLatin1String("kilavuz-c")) {
        QStringList b{QStringLiteral("G00 C0."), QStringLiteral("M68"), QStringLiteral("G00 X100. Z60.")};
        b << tap(s.liveTapM) << QStringLiteral("G84 Z40. F100.") << QStringLiteral("G80") << QStringLiteral("M00 (SIRADA YANDAN KILAVUZ)") << QStringLiteral("G97 S100 M%1").arg(s.liveDir);
        b << tap(s.liveTapM) << QStringLiteral("G88 X60. F100.") << QStringLiteral("G80") << QStringLiteral("G00 Z80.") << QStringLiteral("M67");
        return turn(1912, QStringLiteral("TAHRIKLI G84 VE G88"), m, live(m, false, 100, b));
    }
    if (id == QLatin1String("kutupsal"))
        return turn(1913, QStringLiteral("G12.1"), m,
                     live(m, true, 500,
                          {QStringLiteral("G00 Z50."), QStringLiteral("X60. C0."), QStringLiteral("G12.1 (KUTUPSAL ENTERPOLASYON)"), QStringLiteral("G01 X20. F200"), QStringLiteral("C10."), QStringLiteral("X-20."),
                           QStringLiteral("C-10."), QStringLiteral("X20."), QStringLiteral("C0."), QStringLiteral("X60."), QStringLiteral("G13.1"), QStringLiteral("G00 Z80.")}));
    if (id == QLatin1String("silindirik"))
        return turn(1914, QStringLiteral("G07.1"), m,
                     live(m, true, 500,
                          {QStringLiteral("G00 X60. Z50."), QStringLiteral("C0."), QStringLiteral("G07.1 C30. (SILINDIRIK ENTERPOLASYON R30)"), QStringLiteral("G01 Z30. F200"), QStringLiteral("C90."),
                           QStringLiteral("Z50."), QStringLiteral("C0."), QStringLiteral("G07.1 C0"), QStringLiteral("G00 X100.")}));
    if (id == QLatin1String("cubuk"))
        return turn(1915, QStringLiteral("CUBUK CEKME"), m,
                     {QStringLiteral("#100=3 (TOPLAM ADET)"), QStringLiteral("#101=1 (PARCA SAYACI)"), QStringLiteral("#102=60. (CEKMEDE GIDILECEK Z)"), QStringLiteral("#3901=0 (EKRAN SAYACI SIFIRLA)"),
                      QStringLiteral("#3902=#100 (EKRANDA ISTENEN ADET)"), QStringLiteral("WHILE[#101LE#100]DO1"), QStringLiteral("G97 S200 %1").arg(s.spindleCCW ? QStringLiteral("M04") : QStringLiteral("M03")),
                      QStringLiteral("G00 X100. Z40."), QStringLiteral("M05 (AYNA DURDUR)"), QStringLiteral("G04 X2."), QStringLiteral("%1 (AYNA AC)").arg(s.barOpenM), QStringLiteral("G04 X1.5"),
                      QStringLiteral("G00 Z#102 (CEKME)"), QStringLiteral("%1 (AYNA KAPAT)").arg(s.barCloseM), QStringLiteral("G04 X1.5"), QStringLiteral("IF[#101LT#100]THEN #3901=#101"), QStringLiteral("#101=#101+1"),
                      QStringLiteral("END1")});
    const QString m3 = s.spindleCCW ? QStringLiteral("M04") : QStringLiteral("M03");
    if (id == QLatin1String("poligon")) {
        QStringList b{QStringLiteral("G97 S100 %1").arg(m3), QStringLiteral("G00 X200. Z60.")};
        if (!s.polyOnM.isEmpty()) b << s.polyOnM;
        b << QStringLiteral("G51.2 P1 Q2") << QStringLiteral("G04 U20. (KAFA AYNANIN 2 KATI DONMELI)") << QStringLiteral("G01 X160. F1.") << QStringLiteral("Z40. F0.5") << QStringLiteral("G00 X200.") << QStringLiteral("G50.2");
        if (!s.polyOffM.isEmpty()) b << s.polyOffM;
        return turn(1916, QStringLiteral("POLIGON G51.2"), m, b << QStringLiteral("G00 Z80."));
    }
    if (id == QLatin1String("kama-vurma")) {
        QStringList b;
        if (!s.cAxisOn.isEmpty()) b << s.cAxisOn;
        b << QStringLiteral("G28 H0.") << QStringLiteral("G98") << QStringLiteral("G00 C0.") << QStringLiteral("M68") << QStringLiteral("G00 X40. Z60.");
        for (int i = 0; i < 5; ++i)
            b << QStringLiteral("G00 X40.%1").arg(i) << QStringLiteral("G01 Z35. F4000") << QStringLiteral("G00 X39.") << QStringLiteral("Z60.");
        b << QStringLiteral("Z80.") << QStringLiteral("M67");
        if (!s.cAxisOff.isEmpty()) b << s.cAxisOff;
        return turn(1917, QStringLiteral("KAMA KANALI VURMA"), m, b << QStringLiteral("G99"));
    }
    if (id == QLatin1String("devir-dalga"))
        return turn(1918, QStringLiteral("DEVIR DALGALANDIRMA"), m,
                    {QStringLiteral("G97 S600 %1").arg(m3), QStringLiteral("G00 X150. Z80."), QStringLiteral("Z70."), QStringLiteral("G04 U5."), QStringLiteral("%1 (DALGALANMA ACIK)").arg(s.waveOnM), QStringLiteral("G04 U20."),
                     QStringLiteral("%1 (DALGALANMA KAPALI)").arg(s.waveOffM), QStringLiteral("G04 U5."), QStringLiteral("G00 Z90."), QStringLiteral("Z100.")});
    if (id == QLatin1String("konik-dis"))
        return turn(1919, QStringLiteral("KONIK DIS G76 R"), m,
                    {QStringLiteral("G97 S200 %1").arg(m3), QStringLiteral("G00 X50. Z60."), QStringLiteral("G76 P020055 Q50 R0.03"), QStringLiteral("G76 X42. Z40. R-0.625 P1000 Q400 F2."), QStringLiteral("G00 X50."),
                     QStringLiteral("Z80.")});
    if (id.startsWith(QLatin1String("tel-"))) return wireCode(id, m);
    return QString();
}

Result result(const QString &id) {
    QSettings q;
    q.beginGroup(key(id));
    Result r;
    r.state = State(std::clamp(q.value(QStringLiteral("durum")).toInt(), 0, 2));
    r.date = q.value(QStringLiteral("tarih")).toDate();
    r.note = q.value(QStringLiteral("not")).toString();
    return r;
}

void setResult(const QString &id, const Result &r) {
    QSettings q;
    q.beginGroup(key(id));
    q.setValue(QStringLiteral("durum"), int(r.state));
    q.setValue(QStringLiteral("tarih"), r.date);
    q.setValue(QStringLiteral("not"), r.note);
}

QStringList used(Program p, const QString &nc, const QStringList &extra) {
    static const QRegularExpression comment(QStringLiteral("\\([^)\\n]*\\)"));
    QString c = nc;
    c.remove(comment);
    auto has = [&c](const char *re) { return QRegularExpression(QString::fromLatin1(re), QRegularExpression::MultilineOption).match(c).hasMatch(); };
    QStringList out = extra;
    if (p == Program::Mill) {
        if (has("\\bG52 [XYZ]|\\bM98 H")) out << QStringLiteral("coklu-g52");
        if (has("\\bG54\\.1 ?P")) out << QStringLiteral("coklu-g541");
        if (has("\\bG(84|74) X")) out << QStringLiteral("kilavuz-freze");
        if (has("\\bG(84|74) X.*\\bQ")) out << QStringLiteral("kilavuz-gaga");
        if (has("\\bA-?[0-9.]")) out << QStringLiteral("dort-eksen");
    } else if (p == Program::Lathe) {
        if (has("^G84 X")) out << QStringLiteral("kilavuz");
        if (has("^G84 Z|^G88 ")) out << QStringLiteral("kilavuz-c");
        if (has("^G12\\.1")) out << QStringLiteral("kutupsal");
        if (has("^G07\\.1")) out << QStringLiteral("silindirik");
        if (has("^WHILE\\[")) out << QStringLiteral("cubuk");
        if (has("^G51\\.2")) out << QStringLiteral("poligon");
        if (has("^G76 X.*\\bR-?[0-9.]")) out << QStringLiteral("konik-dis");
        if (nc.contains(QStringLiteral("(KAMA KANALI: DELIK")) || nc.contains(QStringLiteral("- KAMA KANALI VURMA)"))) out << QStringLiteral("kama-vurma");
        if (nc.contains(QStringLiteral("DALGALANMA ACIK"))) out << QStringLiteral("devir-dalga");
    } else {
        static const QRegularExpression alone(QStringLiteral("^(?:N\\d+ )?A-?([0-9.]+)"), QRegularExpression::MultilineOption);
        // Tek başına A: 0.1 dereceden küçükse dik kesimin açı telafisi, büyükse konik
        bool small = false, cone = false;
        for (auto it = alone.globalMatch(c); it.hasNext();) {
            const double a = it.next().captured(1).toDouble();
            (a >= 0.1 ? cone : small) |= a > 0;
        }
        if (small || has("\\bG104\\b")) out << QStringLiteral("tel-kose");
        if (has("\\bQAIC\\b")) out << QStringLiteral("tel-bsa");
        c.remove(alone);
        if (cone || has("\\bA-?[0-9.]")) out << QStringLiteral("tel-konik-a");
        if (nc.contains(QStringLiteral("(DEVAM"))) out << QStringLiteral("tel-devam");
        if (has("\\bU-?[0-9.]|\\bG14[12]\\b")) out << QStringLiteral("tel-4eksen-g");
    }
    out.removeDuplicates();
    out.erase(std::remove_if(out.begin(), out.end(), [](const QString &id) { return !find(id) || result(id).state == State::Works; }), out.end());
    return out;
}

QStringList warnings(Program p, const QString &nc, const QStringList &extra) {
    QStringList out, untried;
    for (const QString &id : used(p, nc, extra)) {
        const Result r = result(id);
        if (r.state == State::Problem)
            out << QStringLiteral("Bu kod tezgahta sorun çıkardı (%1): %2%3").arg(r.date.toString(QStringLiteral("dd.MM.yyyy")), find(id)->title, r.note.isEmpty() ? QString() : QStringLiteral(". Notun: ") + r.note);
        else untried << find(id)->title;
    }
    if (!untried.isEmpty()) out << QStringLiteral("Tezgahta denenmemiş kod var: %1. NC Kod > Tezgah denemeleri'nde kısa deneme programı hazır").arg(untried.join(QStringLiteral("; ")));
    return out;
}

}  // namespace trial
