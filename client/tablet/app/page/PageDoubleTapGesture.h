#pragma once
#include "DoubleTapGesture.h"
#include <QtQml/qqmlregistration.h>

struct PageDoubleTapGesture {
    Q_GADGET
    QML_FOREIGN(DoubleTapGesture)
    QML_NAMED_ELEMENT(PageDoubleTapGesture)
};
