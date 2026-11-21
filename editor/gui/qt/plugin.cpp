// Copyright (C) 2020-2023 Sami Väisänen
// Copyright (C) 2020-2023 Ensisoft http://www.ensisoft.com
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

#include "config.h"

#include <QIcon>
#include <QString>
#include <QtPlugin>
#include <QPainter>
#include <QtDesigner/QExtensionFactory>
#include <QtDesigner/QExtensionManager>
#include <QtDesigner/QDesignerFormEditorInterface>
#include <QtDesigner/QDesignerFormWindowInterface>
#include <QtDesigner/QDesignerContainerExtension>
#include <QtDesigner/QDesignerPropertySheetExtension>

#include "plugin.h"
#include "../vector2.h"
#include "../vector3.h"
#include "../vector4.h"
#include "../timewidget.h"
#include "../doubleslider.h"
#include "../spinboxwidget.h"
#include "../rangewidget.h"
#include "../treewidget.h"
#include "../curvewidget.h"
#include "../collapsible_widget.h"
#include "../svg/svgview.h"

#include "../ui_widgetstylewidget.h"

namespace gui {

    WidgetStyleWidget::WidgetStyleWidget(QWidget* parent)
            : QWidget(parent)
    {
        style = new Ui::Style();
        style->setupUi(this);
    }

    WidgetStyleWidget::~WidgetStyleWidget()
    {
        delete style;
    }

    GfxWidget::GfxWidget(QWidget* parent) : QWidget(parent)
    {

    }
    GfxWidget::~GfxWidget()
    {

    }
    void GfxWidget::paintEvent(QPaintEvent* paint)
    {
        auto rect = this->rect();

        QPainter painter(this);
        painter.fillRect(rect, QColor(0x23, 0x23, 0x23, 0xff));
        painter.drawText(rect, Qt::AlignVCenter | Qt::AlignHCenter, "DETONATOR\nIS\nAWESOME!");
    }

} // namespace

GfxWidgetPlugin::GfxWidgetPlugin(QObject* parent)
        :  QObject(parent)
{}

bool GfxWidgetPlugin::isContainer() const
{
    return false;
}
bool GfxWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon GfxWidgetPlugin::icon() const
{
    return QIcon();
}
QString GfxWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::GfxWidget\" name=\"widget\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>200</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString GfxWidgetPlugin::group() const
{
    return "DETONATOR2D";
}
QString GfxWidgetPlugin::includeFile() const
{
    return "gfxwidget.h";
}
QString GfxWidgetPlugin::name() const
{
    return "gui::GfxWidget";
}
QString GfxWidgetPlugin::toolTip() const
{
    return "";
}
QString GfxWidgetPlugin::whatsThis() const
{
    return "";
}
QWidget* GfxWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::GfxWidget(parent);
}
void GfxWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


Vector2WidgetPlugin::Vector2WidgetPlugin(QObject* parent)
  :  QObject(parent)
{}

bool Vector2WidgetPlugin::isContainer() const
{
    return false;
}
bool Vector2WidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon Vector2WidgetPlugin::icon() const
{
    return QIcon();
}
QString Vector2WidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::Vector2\" name=\"vec2\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>20</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString Vector2WidgetPlugin::group() const
{
    return "DETONATOR2D";
}
QString Vector2WidgetPlugin::includeFile() const
{
    return "vector2.h";
}
QString Vector2WidgetPlugin::name() const
{
    return "gui::Vector2";
}
QString Vector2WidgetPlugin::toolTip() const
{
    return "";
}
QString Vector2WidgetPlugin::whatsThis() const
{
    return "";
}
QWidget* Vector2WidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::Vector2(parent);
}
void Vector2WidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


Vector2iWidgetPlugin::Vector2iWidgetPlugin(QObject* parent)
  :  QObject(parent)
{}

bool Vector2iWidgetPlugin::isContainer() const
{
    return false;
}
bool Vector2iWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon Vector2iWidgetPlugin::icon() const
{
    return QIcon();
}
QString Vector2iWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::Vector2i\" name=\"vec2\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>20</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString Vector2iWidgetPlugin::group() const
{
    return "DETONATOR2D";
}
QString Vector2iWidgetPlugin::includeFile() const
{
    return "vector2.h";
}
QString Vector2iWidgetPlugin::name() const
{
    return "gui::Vector2i";
}
QString Vector2iWidgetPlugin::toolTip() const
{
    return "";
}
QString Vector2iWidgetPlugin::whatsThis() const
{
    return "";
}
QWidget* Vector2iWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::Vector2i(parent);
}
void Vector2iWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


Vector3WidgetPlugin::Vector3WidgetPlugin(QObject* parent)
  :  QObject(parent)
{}

bool Vector3WidgetPlugin::isContainer() const
{
    return false;
}
bool Vector3WidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon Vector3WidgetPlugin::icon() const
{
    return QIcon();
}
QString Vector3WidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::Vector3\" name=\"vec3\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>20</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString Vector3WidgetPlugin::group() const
{
    return "DETONATOR2D";
}
QString Vector3WidgetPlugin::includeFile() const
{
    return "vector3.h";
}
QString Vector3WidgetPlugin::name() const
{
    return "gui::Vector3";
}
QString Vector3WidgetPlugin::toolTip() const
{
    return "";
}
QString Vector3WidgetPlugin::whatsThis() const
{
    return "";
}
QWidget* Vector3WidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::Vector3(parent);
}
void Vector3WidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


Vector3iWidgetPlugin::Vector3iWidgetPlugin(QObject* parent)
  :  QObject(parent)
{}

bool Vector3iWidgetPlugin::isContainer() const
{
    return false;
}
bool Vector3iWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon Vector3iWidgetPlugin::icon() const
{
    return QIcon();
}
QString Vector3iWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::Vector3i\" name=\"vec3\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>20</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString Vector3iWidgetPlugin::group() const
{
    return "DETONATOR2D";
}
QString Vector3iWidgetPlugin::includeFile() const
{
    return "vector3.h";
}
QString Vector3iWidgetPlugin::name() const
{
    return "gui::Vector3i";
}
QString Vector3iWidgetPlugin::toolTip() const
{
    return "";
}
QString Vector3iWidgetPlugin::whatsThis() const
{
    return "";
}
QWidget* Vector3iWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::Vector3i(parent);
}
void Vector3iWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


Vector4WidgetPlugin::Vector4WidgetPlugin(QObject* parent)
  :  QObject(parent)
{}

bool Vector4WidgetPlugin::isContainer() const
{
    return false;
}
bool Vector4WidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon Vector4WidgetPlugin::icon() const
{
    return QIcon();
}
QString Vector4WidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::Vector4\" name=\"vec4\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>20</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString Vector4WidgetPlugin::group() const
{
    return "DETONATOR2D";
}
QString Vector4WidgetPlugin::includeFile() const
{
    return "vector4.h";
}
QString Vector4WidgetPlugin::name() const
{
    return "gui::Vector4";
}
QString Vector4WidgetPlugin::toolTip() const
{
    return "";
}
QString Vector4WidgetPlugin::whatsThis() const
{
    return "";
}
QWidget* Vector4WidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::Vector4(parent);
}
void Vector4WidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


Vector4iWidgetPlugin::Vector4iWidgetPlugin(QObject* parent)
  :  QObject(parent)
{}

bool Vector4iWidgetPlugin::isContainer() const
{
    return false;
}
bool Vector4iWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon Vector4iWidgetPlugin::icon() const
{
    return QIcon();
}
QString Vector4iWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::Vector4i\" name=\"vec4\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>20</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString Vector4iWidgetPlugin::group() const
{
    return "DETONATOR2D";
}
QString Vector4iWidgetPlugin::includeFile() const
{
    return "vector4.h";
}
QString Vector4iWidgetPlugin::name() const
{
    return "gui::Vector4i";
}
QString Vector4iWidgetPlugin::toolTip() const
{
    return "";
}
QString Vector4iWidgetPlugin::whatsThis() const
{
    return "";
}
QWidget* Vector4iWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::Vector4i(parent);
}
void Vector4iWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


TimeWidgetPlugin::TimeWidgetPlugin(QObject* parent)
        : QObject(parent)
{}

bool TimeWidgetPlugin::isContainer() const
{
    return false;
}
bool TimeWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon TimeWidgetPlugin::icon() const
{
    return QIcon();
}
QString TimeWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::TimeWidget\" name=\"time\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>20</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString TimeWidgetPlugin::group() const
{
    return "DETONATOR2D";
}
QString TimeWidgetPlugin::includeFile() const
{
    return "timewidget.h";
}
QString TimeWidgetPlugin::name() const
{
    return "gui::TimeWidget";
}
QString TimeWidgetPlugin::toolTip() const
{
    return "";
}
QString TimeWidgetPlugin::whatsThis() const
{
    return "";
}
QWidget* TimeWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::TimeWidget(parent);
}
void TimeWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


CurveWidgetPlugin::CurveWidgetPlugin(QObject* parent)
        : QObject(parent)
{}

bool CurveWidgetPlugin::isContainer() const
{
    return false;
}
bool CurveWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon CurveWidgetPlugin::icon() const
{
    return QIcon();
}
QString CurveWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::CurveWidget\" name=\"curve\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>200</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString CurveWidgetPlugin::group() const
{
    return "DETONATOR2D";
}

QString CurveWidgetPlugin::includeFile() const
{
    return "curvewidget.h";
}

QString CurveWidgetPlugin::name() const
{
    return "gui::CurveWidget";
}
QString CurveWidgetPlugin::toolTip() const
{
    return "";
}
QString CurveWidgetPlugin::whatsThis() const
{
    return toolTip();
}
QWidget* CurveWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::CurveWidget(parent);
}
void CurveWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


UikWidgetStyleWidgetPlugin::UikWidgetStyleWidgetPlugin(QObject* parent)
        : QObject(parent)
{}

bool UikWidgetStyleWidgetPlugin::isContainer() const
{
    return false;
}
bool UikWidgetStyleWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon UikWidgetStyleWidgetPlugin::icon() const
{
    return QIcon();
}
QString UikWidgetStyleWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::WidgetStyleWidget\" name=\"styleWidget\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>400</width>\n"
           "    <height>400</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString UikWidgetStyleWidgetPlugin::group() const
{
    return "DETONATOR2D";
}

QString UikWidgetStyleWidgetPlugin::includeFile() const
{
    return "widgetstylewidget.h";
}

QString UikWidgetStyleWidgetPlugin::name() const
{
    return "gui::WidgetStyleWidget";
}
QString UikWidgetStyleWidgetPlugin::toolTip() const
{
    return "";
}
QString UikWidgetStyleWidgetPlugin::whatsThis() const
{
    return toolTip();
}
QWidget* UikWidgetStyleWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::WidgetStyleWidget(parent);
}
void UikWidgetStyleWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


QtSvgViewWidgetPlugin::QtSvgViewWidgetPlugin(QObject* parent)
  : QObject(parent)
{}

bool QtSvgViewWidgetPlugin::isContainer() const
{
    return false;
}
bool QtSvgViewWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon QtSvgViewWidgetPlugin::icon() const
{
    return QIcon();
}
QString QtSvgViewWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"SvgViewWidget\" name=\"slider\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>200</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString QtSvgViewWidgetPlugin::group() const
{
    return "DETONATOR2D";
}

QString QtSvgViewWidgetPlugin::includeFile() const
{
    return "svg/svgview.h";
}

QString QtSvgViewWidgetPlugin::name() const
{
    return "SvgViewWidget";
}
QString QtSvgViewWidgetPlugin::toolTip() const
{
    return "";
}
QString QtSvgViewWidgetPlugin::whatsThis() const
{
    return toolTip();
}
QWidget* QtSvgViewWidgetPlugin::createWidget(QWidget *parent)
{
    return new SvgViewWidget(parent);
}
void QtSvgViewWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


DoubleSliderWidgetPlugin::DoubleSliderWidgetPlugin(QObject* parent)
  : QObject(parent)
{}

bool DoubleSliderWidgetPlugin::isContainer() const
{
    return false;
}
bool DoubleSliderWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon DoubleSliderWidgetPlugin::icon() const
{
    return QIcon();
}
QString DoubleSliderWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::DoubleSlider\" name=\"slider\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>100</width>\n"
           "    <height>18</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString DoubleSliderWidgetPlugin::group() const
{
    return "DETONATOR2D";
}

QString DoubleSliderWidgetPlugin::includeFile() const
{
    return "doubleslider.h";
}

QString DoubleSliderWidgetPlugin::name() const
{
    return "gui::DoubleSlider";
}
QString DoubleSliderWidgetPlugin::toolTip() const
{
    return "";
}
QString DoubleSliderWidgetPlugin::whatsThis() const
{
    return toolTip();
}
QWidget* DoubleSliderWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::DoubleSlider(parent);
}
void DoubleSliderWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}

DoubleSpinBoxWidgetPlugin::DoubleSpinBoxWidgetPlugin(QObject* parent)
  : QObject(parent)
{}

bool DoubleSpinBoxWidgetPlugin::isContainer() const
{
    return false;
}
bool DoubleSpinBoxWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon DoubleSpinBoxWidgetPlugin::icon() const
{
    return QIcon();
}
QString DoubleSpinBoxWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::DoubleSpinBox\" name=\"spinBox\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>100</width>\n"
           "    <height>30</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString DoubleSpinBoxWidgetPlugin::group() const
{
    return "DETONATOR2D";
}

QString DoubleSpinBoxWidgetPlugin::includeFile() const
{
    return "spinboxwidget.h";
}

QString DoubleSpinBoxWidgetPlugin::name() const
{
    return "gui::DoubleSpinBox";
}
QString DoubleSpinBoxWidgetPlugin::toolTip() const
{
    return "";
}
QString DoubleSpinBoxWidgetPlugin::whatsThis() const
{
    return toolTip();
}
QWidget* DoubleSpinBoxWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::DoubleSpinBox(parent);
}
void DoubleSpinBoxWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


RangeWidgetPlugin::RangeWidgetPlugin(QObject* parent)
  : QObject(parent)
{}

bool RangeWidgetPlugin::isContainer() const
{
    return false;
}
bool RangeWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon RangeWidgetPlugin::icon() const
{
    return QIcon();
}
QString RangeWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::RangeWidget\" name=\"rangeWidget\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>30</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString RangeWidgetPlugin::group() const
{
    return "DETONATOR2D";
}

QString RangeWidgetPlugin::includeFile() const
{
    return "rangewidget.h";
}

QString RangeWidgetPlugin::name() const
{
    return "gui::RangeWidget";
}
QString RangeWidgetPlugin::toolTip() const
{
    return "";
}
QString RangeWidgetPlugin::whatsThis() const
{
    return toolTip();
}
QWidget* RangeWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::RangeWidget(parent);
}
void RangeWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}


TreeWidgetPlugin::TreeWidgetPlugin(QObject* parent)
  : QObject(parent)
{}

bool TreeWidgetPlugin::isContainer() const
{
    return false;
}
bool TreeWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon TreeWidgetPlugin::icon() const
{
    return QIcon();
}
QString TreeWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::TreeWidget\" name=\"treeWidget\">\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>200</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "</ui>\n";
}
QString TreeWidgetPlugin::group() const
{
    return "DETONATOR2D";
}

QString TreeWidgetPlugin::includeFile() const
{
    return "treewidget.h";
}

QString TreeWidgetPlugin::name() const
{
    return "gui::TreeWidget";
}
QString TreeWidgetPlugin::toolTip() const
{
    return "";
}
QString TreeWidgetPlugin::whatsThis() const
{
    return "";
}
QWidget* TreeWidgetPlugin::createWidget(QWidget *parent)
{
    return new gui::TreeWidget(parent);
}
void TreeWidgetPlugin::initialize(QDesignerFormEditorInterface *core)
{
    initialized = true;
}

CollapsibleWidgetPlugin::CollapsibleWidgetPlugin(QObject* parent)
  : QObject(parent)
{
    //qDebug("CollapsibleWidgetPlugin::CollapsibleWidgetPlugin");
}

bool CollapsibleWidgetPlugin::isContainer() const
{
    return true;
}
bool CollapsibleWidgetPlugin::isInitialized() const
{
    return initialized;
}
QIcon CollapsibleWidgetPlugin::icon() const
{
    return QIcon();
}
QString CollapsibleWidgetPlugin::domXml() const
{
    return "<ui language=\"c++\">\n"
           " <widget class=\"gui::CollapsibleWidget\" name=\"fooWidget\">\n"
           "  <widget class=\"QWidget\" name=\"page\" />\n"
           "  <property name=\"geometry\">\n"
           "   <rect>\n"
           "    <x>0</x>\n"
           "    <y>0</y>\n"
           "    <width>200</width>\n"
           "    <height>300</height>\n"
           "   </rect>\n"
           "  </property>\n"
           " </widget>\n"
           "<customwidgets>\n"
               "<customwidget>\n"
                 "<class>\"gui::CollapsibleWidget\"</class>\n"
                 "<extends>QWidget</extends>\n"
                 "<addpagemethod>AddPage</addpagemethod>\n"
               "</customwidget>\n"
           "</customwidgets>\n"
           "</ui>\n";
}
QString CollapsibleWidgetPlugin::group() const
{
    return "DETONATOR2D";
}

QString CollapsibleWidgetPlugin::includeFile() const
{
    return "collapsible_widget.h";
}

QString CollapsibleWidgetPlugin::name() const
{
    return "gui::CollapsibleWidget";
}
QString CollapsibleWidgetPlugin::toolTip() const
{
    return "";
}
QString CollapsibleWidgetPlugin::whatsThis() const
{
    return "";
}
QWidget* CollapsibleWidgetPlugin::createWidget(QWidget *parent)
{
    //qDebug("CollapsibleWidgetPlugin::createWidget");
    return new gui::CollapsibleWidget(parent);
}
void CollapsibleWidgetPlugin::initialize(QDesignerFormEditorInterface* formEditor)
{
    if (initialized)
        return;

    QExtensionManager* manager = formEditor->extensionManager();
    QExtensionFactory* factory = new CollapsibleWidgetExtensionFactory(manager);

    Q_ASSERT(manager != 0);
    manager->registerExtensions(factory, Q_TYPEID(QDesignerContainerExtension));

    initialized = true;
    //qDebug("CollapsibleWidgetPlugin::initialize");
}

MyCustomWidgets::MyCustomWidgets(QObject* parent)
  : QObject(parent)
{
    widgets.append(new RangeWidgetPlugin(this));
    widgets.append(new TreeWidgetPlugin(this));
    widgets.append(new CollapsibleWidgetPlugin(this));
    widgets.append(new DoubleSpinBoxWidgetPlugin(this));
    widgets.append(new DoubleSliderWidgetPlugin(this));
    widgets.append(new QtSvgViewWidgetPlugin(this));
    widgets.append(new UikWidgetStyleWidgetPlugin(this));
    widgets.append(new CurveWidgetPlugin(this));
    widgets.append(new TimeWidgetPlugin(this));
    widgets.append(new Vector2WidgetPlugin(this));
    widgets.append(new Vector2iWidgetPlugin(this));
    widgets.append(new Vector3WidgetPlugin(this));
    widgets.append(new Vector3iWidgetPlugin(this));
    widgets.append(new Vector4WidgetPlugin(this));
    widgets.append(new Vector4iWidgetPlugin(this));
    widgets.append(new GfxWidgetPlugin(this));
}

QList<QDesignerCustomWidgetInterface*> MyCustomWidgets::customWidgets() const
{
    return widgets;
}

CollapsibleWidgetContainerExtension::CollapsibleWidgetContainerExtension(gui::CollapsibleWidget *widget, QObject *parent)
    : QObject(parent)
    , myWidget(widget)
{
}
bool CollapsibleWidgetContainerExtension::canAddWidget() const
{
    // This should return false for containers that have a single, fixed page, for example QScrollArea or QDockWidget.

    return false;
}
void CollapsibleWidgetContainerExtension::addWidget(QWidget *widget)
{
    // Adds the given page to the container by appending it to the extension's list of pages.
    //qDebug("CollapsibleWidgetContainerExtension::addWidget, widget=%p");
    myWidget->AddPage(widget);
}
int CollapsibleWidgetContainerExtension::count() const
{
    // Returns the number of pages in the container.

    //qDebug("CollapsibleWidgetContainerExtension::count");
    return myWidget->GetCount();

}
int CollapsibleWidgetContainerExtension::currentIndex() const
{
    // Returns the index of the currently selected page in the container.
    //qDebug("CollapsibleWidgetContainer::currentIndex");
    return mCurrentIndex;
}


void CollapsibleWidgetContainerExtension::insertWidget(int index, QWidget *widget)
{
    //qDebug("CollapsibleWidgetContainer::insertWidget, index=%d, widget=%p", index, widget);
}
bool CollapsibleWidgetContainerExtension::canRemove(int index) const
{
    //qDebug("CollapsibleWidgetContainer::canRemove, index=%d", index);
    return false;
}

void CollapsibleWidgetContainerExtension::remove(int index)
{
    //qDebug("CollapsibleWidgetContainer::remove, index=%d", index);
}
void CollapsibleWidgetContainerExtension::setCurrentIndex(int index)
{
    //qDebug("CollapsibleWidgetContainer::setCurrentIndex, index=%d", index);
}
QWidget* CollapsibleWidgetContainerExtension::widget(int index) const
{
    //qDebug("CollapsibleWidgetContainer::widget, index=%d, myWidget=%p", index, myWidget);
    return myWidget->GetWidget(index);
}

CollapsibleWidgetExtensionFactory::CollapsibleWidgetExtensionFactory(QExtensionManager *parent)
  : QExtensionFactory(parent)
{}

QObject *CollapsibleWidgetExtensionFactory::createExtension(QObject *object,
                                                            const QString &iid,
                                                            QObject *parent) const
{
    auto *widget = qobject_cast<gui::CollapsibleWidget*>(object);

    //qDebug("CollapsibleWidgetExtensionFactory: object=%p, class='%s', widget=%p", object, object->metaObject()->className(), widget);

    if (widget && (iid == Q_TYPEID(QDesignerContainerExtension)))
        return new CollapsibleWidgetContainerExtension(widget, parent);

    //qDebug("CollapsibleWidgetExtensionFactory null return");
    return nullptr;
}
//! [1]