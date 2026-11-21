// Copyright (C) 2020-2025 Sami Väisänen
// Copyright (C) 2020-2025 Ensisoft http://www.ensisoft.com
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.


#pragma once

#include "config.h"

#include "warnpush.h"
#  include <QObject>
#  include <QWidget>
#  include <QString>
#  include <QtUiPlugin/QDesignerExportWidget>
#  include <glm/vec4.hpp>
#include "warnpop.h"

namespace Ui {
    class Vector4;
    class Vector4i;
}

namespace gui
{
    class DESIGNER_PLUGIN_EXPORT Vector4 : public QWidget
    {
        Q_OBJECT
        Q_PROPERTY(qreal min    READ minimum WRITE setMinimum DESIGNABLE true)
        Q_PROPERTY(qreal max    READ maximum WRITE setMaximum DESIGNABLE true)
        Q_PROPERTY(qreal x      READ x       WRITE setX       DESIGNABLE true)
        Q_PROPERTY(qreal y      READ y       WRITE setY       DESIGNABLE true)
        Q_PROPERTY(qreal z      READ z       WRITE setZ       DESIGNABLE true)
        Q_PROPERTY(qreal w      READ w       WRITE setW       DESIGNABLE true)
        Q_PROPERTY(bool    labels READ getShowLabels WRITE setShowLabels DESIGNABLE true)
        Q_PROPERTY(QString suffix READ getSuffix     WRITE setSuffix     DESIGNABLE true)
        Q_PROPERTY(bool    wrapping READ getWrapping WRITE setWrapping DESIGNABLE true)

    public:
        Vector4(QWidget* parent);
       ~Vector4();

        qreal x() const
        { return GetX(); }
        qreal y() const
        { return GetY(); }
        qreal z() const
        { return GetZ(); }
        qreal w() const
        { return GetW(); }

        void setX(qreal x)
        { SetX(x); }
        void setY(qreal y)
        { SetY(y); }
        void setZ(qreal z)
        { SetZ(z); }
        void setW(qreal w)
        { SetW(w); }

        void SetX(float x);
        void SetY(float y);
        void SetZ(float z);
        void SetW(float w);

        float GetX() const;
        float GetY() const;
        float GetZ() const;
        float GetW() const;

        glm::vec4 GetVec4() const;
        glm::vec4 GetValue() const;
        void SetVec4(const glm::vec4& value);
        void SetValue(const glm::vec4& value);

        qreal minimum() const;
        qreal maximum() const;
        void setMinimum(qreal min);
        void setMaximum(qreal max);

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

        bool getShowLabels() const;
        void setShowLabels(bool val);

        QString getSuffix() const;
        void setSuffix(QString suffix);

        bool getWrapping() const;
        void setWrapping(bool wrapping);

    signals:
        void ValueChanged(const Vector4* vector);
    private slots:
        void on_X_valueChanged(double);
        void on_Y_valueChanged(double);
        void on_Z_valueChanged(double);
        void on_W_valueChanged(double);

    private:
        Ui::Vector4* mUI = nullptr;
        bool mLabelsVisible = true;
    };

    class DESIGNER_PLUGIN_EXPORT Vector4i : public QWidget
    {
        Q_OBJECT
        Q_PROPERTY(int min    READ minimum WRITE setMinimum DESIGNABLE true)
        Q_PROPERTY(int max    READ maximum WRITE setMaximum DESIGNABLE true)
        Q_PROPERTY(int x      READ x       WRITE setX       DESIGNABLE true)
        Q_PROPERTY(int y      READ y       WRITE setY       DESIGNABLE true)
        Q_PROPERTY(int z      READ z       WRITE setZ       DESIGNABLE true)
        Q_PROPERTY(int w      READ w       WRITE setW       DESIGNABLE true)
        Q_PROPERTY(bool    labels READ getShowLabels WRITE setShowLabels DESIGNABLE true)
        Q_PROPERTY(QString suffix READ getSuffix     WRITE setSuffix     DESIGNABLE true)
        Q_PROPERTY(bool    wrapping READ getWrapping WRITE setWrapping DESIGNABLE true)

    public:
        Vector4i(QWidget* parent);
       ~Vector4i();

        int x() const
        { return GetX(); }
        int y() const
        { return GetY(); }
        int z() const
        { return GetZ(); }
        int w() const
        { return GetW(); }

        void setX(int x)
        { SetX(x); }
        void setY(int y)
        { SetY(y); }
        void setZ(int z)
        { SetZ(z); }
        void setW(int w)
        { SetW(w); }

        void SetX(int x);
        void SetY(int y);
        void SetZ(int z);
        void SetW(int w);

        int GetX() const;
        int GetY() const;
        int GetZ() const;
        int GetW() const;

        glm::ivec4 GetVec4() const;
        glm::ivec4 GetValue() const;
        void SetVec4(const glm::ivec4& value);
        void SetValue(const glm::ivec4& value);

        int minimum() const;
        int maximum() const;
        void setMinimum(int min);
        void setMaximum(int max);

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

        bool getShowLabels() const;
        void setShowLabels(bool val);

        QString getSuffix() const;
        void setSuffix(QString suffix);

        bool getWrapping() const;
        void setWrapping(bool wrapping);

    signals:
        void ValueChanged(const Vector4i* vector);
    private slots:
        void on_X_valueChanged(int);
        void on_Y_valueChanged(int);
        void on_Z_valueChanged(int);
        void on_W_valueChanged(int);

    private:
        Ui::Vector4i* mUI = nullptr;
        bool mLabelsVisible = true;
    };
} // namespace
