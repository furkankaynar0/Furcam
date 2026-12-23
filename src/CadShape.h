#pragma once
// STEP / IGES dosyasını OpenCASCADE şekli olarak okur (yalnız OpenCASCADE'li derlemede, .cpp dosyalarından kullanılır)
#ifdef FURCAM_HAVE_OCCT
#include <QString>
#include <TopoDS_Shape.hxx>

namespace cadimport {
// Birim mm'ye çevrilir. Okunamazsa boş şekil döner, error doldurulur. Standard_Failure atabilir.
TopoDS_Shape readShape(const QString &path, QString *error);
}
#endif
