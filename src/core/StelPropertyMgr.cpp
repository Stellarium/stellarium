#include "StelPropertyMgr.hpp"
#include <QtDebug>
#include <QApplication>
#include <QJsonArray>
#include <QRegularExpression>
#include "VecMath.hpp"

Q_LOGGING_CATEGORY(Property,"stel.Properties", QtInfoMsg)

StelProperty::StelProperty(const QString &id, QObject *target, const QMetaProperty& prop)
	: id(id), target(target), prop(prop)
{
	setObjectName(id);
	if(prop.hasNotifySignal())
		connect(target,prop.notifySignal(),this,metaObject()->method(this->metaObject()->indexOfSlot("propertyChanged()")));
}

QVariant StelProperty::getValue() const
{
	return prop.read(target);
}

bool StelProperty::setValue(const QVariant &value) const
{
	//check if the property already has the specified value
	//preventing some unnecessary events
	if(getValue() == value)
		return true;
	return prop.write(target,value);
}

bool StelProperty::isReadOnly() const
{
	return !prop.isWritable();
}

bool StelProperty::isSynchronizable() const
{
	return prop.isWritable() && prop.isStored();
}

bool StelProperty::canNotify() const
{
	return prop.hasNotifySignal();
}

QMetaType::Type StelProperty::getType() const
{
	//Qt is quite funky when it comes to QVariant::Type vs QMetaType::Type, see
	//https://doc.qt.io/qt-5/qvariant.html#type
	//and https://stackoverflow.com/questions/31290606/qmetatypefloat-not-in-qvarianttype
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return static_cast<QMetaType::Type>(prop.typeId());
#else
	return static_cast<QMetaType::Type>(prop.type());
#endif
}

void StelProperty::propertyChanged()
{
	QVariant val = prop.read(target);
	Q_ASSERT(val.isValid());
	emit changed(val);
}

StelPropertyMgr::StelPropertyMgr()
{
	rebuildJsonExcludeFilter();
}

StelPropertyMgr::~StelPropertyMgr()
{
}

StelProperty* StelPropertyMgr::registerProperty(const QString& id, QObject* target, const char* propertyName)
{
	int idx = target->metaObject()->indexOfProperty(propertyName);
	if(idx<0)
		qFatal("Property '%s' missing on object '%s' for StelProperty '%s'",propertyName, qPrintable(target->objectName()), qPrintable(id));

	return registerProperty(id,target,target->metaObject()->property(idx));
}

StelProperty* StelPropertyMgr::registerProperty(const QString &id, QObject *target,const QMetaProperty &prop)
{
	//check if the ID is already existing
	if(propMap.contains(id))
		qFatal("StelProperty with id '%s' already existing, please fix...",qPrintable(id));

	StelProperty* stelProp = new StelProperty(id,target,prop);
	stelProp->setParent(this);

	//react to the property changed event
	connect(stelProp, &StelProperty::changed, this, &StelPropertyMgr::onStelPropChanged);

	//check if the property is valid, crash otherwise
	//this may reveal if a qRegisterMetaType or similar is needed
	QVariant value = stelProp->getValue();
	if(!value.isValid())
		qFatal("StelProperty %s can not be read. Missing READ or need to register MetaType?",id.toUtf8().constData());

#if 0
	QString debugStr=(stelProp->isReadOnly()?"readonly":"readwrite");
	if(stelProp->canNotify())
		debugStr.append(" notify");
	qDebug()<<"StelProperty"<<id<<"registered, properties:"<<debugStr<<", value:"<<value;
#endif

	propMap.insert(id,stelProp);
	return stelProp;
}

QList<StelProperty*> StelPropertyMgr::getAllProperties() const
{
	return propMap.values();
}

StelProperty* StelPropertyMgr::getProperty(const QString &id, const bool noWarning) const
{
	StelProperty* prop = propMap.value(id);
	if((!prop) && (!noWarning))
		qWarning()<<"StelProperty"<<id<<"not found";
	return prop;
}

void StelPropertyMgr::onStelPropChanged(const QVariant &val)
{
	StelProperty* prop = qobject_cast<StelProperty*>(sender());
	qCDebug(Property)<<"StelProperty"<<prop->getId()<<"changed, value"<<val;
	emit stelPropertyChanged(prop, val);
}

QStringList StelPropertyMgr::getPropertyList() const
{
	return propMap.keys();
}

void StelPropertyMgr::registerObject(QObject *obj)
{
	const QString name = obj->objectName();
	//make sure an object name is set, and does not contain a dot
	if(name.isEmpty() || name.contains('.'))
		qFatal("[StelPropertyMgr] Object name '%s' is invalid, must be non-empty and without a dot", qPrintable(name));

	if(!registeredObjects.contains(name))
	{
		//just a sanity check that we dont have the same object registered under a different name
		Q_ASSERT(registeredObjects.key(obj).isEmpty());

#ifndef NDEBUG
		qCDebug(Property)<<"[StelPropertyMgr] Registering object"<<name;
#endif

		//iterate and store the static properties, dynamic ones are skipped
		const QMetaObject* metaObj = obj->metaObject();
		for(int i = metaObj->propertyOffset(); i < metaObj->propertyCount(); ++i)
		{
			QMetaProperty metaProp = metaObj->property(i);
			QString propName = name +'.'+metaProp.name();
			registerProperty(propName,obj,metaProp);
		}

		registeredObjects.insert(name,obj);
	}
}

QVariant StelPropertyMgr::getStelPropertyValue(const QString &id, const bool noWarning) const
{
	StelProperty* prop = getProperty(id, noWarning);
	if(prop)
	{
		return prop->getValue();
	}
	//return an invalid qvariant
	return QVariant();
}

bool StelPropertyMgr::setStelPropertyValue(const QString &id, const QVariant &value, const bool noWarning) const
{
	StelProperty* prop = getProperty(id, noWarning);
	if(prop)
	{
		return prop->setValue(value);
	}
	return false;
}

QMetaProperty StelPropertyMgr::getMetaProperty(const QString &id) const
{
	StelProperty* prop = getProperty(id);
	if(prop)
	{
		return prop->getMetaProp();
	}
	//return an invalid metaprop
	return QMetaProperty();
}

namespace
{
// floats converted to double show noise digits (0.3f -> 0.30000001192092896). Find the shortest number that still gives the same float.
double shortestDouble(const float f)
{
	const double d = QString::number(static_cast<double>(f), 'g', 7).toDouble();
	return (static_cast<float>(d) == f) ? d : QString::number(static_cast<double>(f), 'g', 9).toDouble();
}
double shortestDouble(const double d) { return d; }
double shortestDouble(const int i) { return i; }

template <class V> bool vecToJson(const QVariant& var, const int dim, QJsonValue& json)
{
	if (var.userType() != qMetaTypeId<V>())
		return false;
	const V vec = var.value<V>();
	QJsonArray arr;
	for (int i = 0; i < dim; ++i)
		arr.append(shortestDouble(vec[i]));
	json = arr;
	return true;
}

template <class V> bool vecFromJson(const QJsonValue& json, const int typeId, const int dim, QVariant& var)
{
	if (typeId != qMetaTypeId<V>())
		return false;
	const QJsonArray arr = json.toArray();
	if (arr.size() != dim)
		return true; // right type, but bad data: leave var invalid.
	V vec;
	for (int i = 0; i < dim; ++i)
	{
		if (!arr.at(i).isDouble())
			return true;
		vec[i] = static_cast<std::remove_reference_t<decltype(vec[i])>>(arr.at(i).toDouble());
	}
	var = QVariant::fromValue(vec);
	return true;
}

bool isJsonNumberType(const int typeId)
{
	switch (typeId)
	{
		case QMetaType::Int: case QMetaType::UInt: case QMetaType::LongLong: case QMetaType::ULongLong:
		case QMetaType::Short: case QMetaType::UShort: case QMetaType::Float: case QMetaType::Double:
			return true;
		default:
			return false;
	}
}

// Convert property value to JSON. Returns false if this data type is not supported.
bool propertyValueToJson(const QMetaProperty& prop, const QVariant& var, QJsonValue& json)
{
	if (prop.isEnumType())
	{
		json = var.toInt();
		return true;
	}
	const int typeId = prop.userType();
	if (typeId == QMetaType::Float)
	{
		json = shortestDouble(var.toFloat());
		return true;
	}
	if (typeId == QMetaType::Bool || typeId == QMetaType::QString || typeId == QMetaType::QStringList || isJsonNumberType(typeId))
	{
		json = QJsonValue::fromVariant(var);
		return true;
	}
	return vecToJson<Vec3f>(var, 3, json) || vecToJson<Vec3d>(var, 3, json) || vecToJson<Vec3i>(var, 3, json) ||
	       vecToJson<Vec2f>(var, 2, json) || vecToJson<Vec2d>(var, 2, json) || vecToJson<Vec2i>(var, 2, json) ||
	       vecToJson<Vec4f>(var, 4, json) || vecToJson<Vec4d>(var, 4, json) || vecToJson<Vec4i>(var, 4, json);
}

// Convert JSON to a QVariant of exactly the property's data type. Returns an invalid QVariant if the JSON value does not fit.
QVariant propertyValueFromJson(const QMetaProperty& prop, const QJsonValue& json)
{
	if (prop.isEnumType())
		return json.isDouble() ? QVariant(json.toInt()) : QVariant(); // QMetaProperty::write() accepts int for enums
	const int typeId = prop.userType();
	QVariant var;
	if (vecFromJson<Vec3f>(json, typeId, 3, var) || vecFromJson<Vec3d>(json, typeId, 3, var) || vecFromJson<Vec3i>(json, typeId, 3, var) ||
	    vecFromJson<Vec2f>(json, typeId, 2, var) || vecFromJson<Vec2d>(json, typeId, 2, var) || vecFromJson<Vec2i>(json, typeId, 2, var) ||
	    vecFromJson<Vec4f>(json, typeId, 4, var) || vecFromJson<Vec4d>(json, typeId, 4, var) || vecFromJson<Vec4i>(json, typeId, 4, var))
		return var;
	// Be strict: QVariant would happily convert e.g. the string "off" to bool true.
	const bool typeFits = (typeId == QMetaType::Bool        && json.isBool())
			   || (typeId == QMetaType::QString     && json.isString())
			   || (typeId == QMetaType::QStringList && json.isArray())
			   || (isJsonNumberType(typeId)         && json.isDouble());
	if (!typeFits)
		return QVariant();
	var = json.toVariant();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	if (!var.convert(QMetaType(typeId)))
#else
	if (!var.convert(typeId))
#endif
		return QVariant();
	return var;
}
} // namespace

bool StelPropertyMgr::isExcludedFromJson(const QString &id) const
{
	return jsonExcludeFilter.match(id).hasMatch();
}

void StelPropertyMgr::setJsonExcludePatterns(const QStringList &patterns)
{
	jsonExcludePatterns.clear();
	for (const auto& p : patterns)
	{
		if (!p.trimmed().isEmpty())
			jsonExcludePatterns << p.trimmed();
	}
	rebuildJsonExcludeFilter();
}

void StelPropertyMgr::rebuildJsonExcludeFilter()
{
	// '*' is a wildcard. Extend when other properties turn out to be unsuitable for storing/restoring a scene.
	static const QStringList builtinPatterns = {
		"MainView.*",      // window and screenshot configuration. Includes artist/copyright names.
		"StelGui.*",       // GUI layout
		"SearchDialog.*",
		"ObsListDialog.*",
		"StelApp.guiFontSize",
		"StelApp.screenFontSize",
		"StelApp.screenButtonScale",
		"StelApp.flagImmediateSave",
		"*.default*ID",    // defaultLandscapeID, defaultSkyCultureID: startup configuration, not current state
		"*Path"            // paths on the local file system: private, and meaningless on other computers
	};
	QStringList parts;
	for (const auto& p : builtinPatterns + jsonExcludePatterns)
		parts << QRegularExpression::escape(p).replace("\\*", ".*");
	jsonExcludeFilter = QRegularExpression("^(" + parts.join('|') + ")$", QRegularExpression::CaseInsensitiveOption);
}

QJsonObject StelPropertyMgr::getPropertiesAsJson() const
{
	QJsonObject result;
	for (auto it = registeredObjects.constBegin(); it != registeredObjects.constEnd(); ++it)
	{
		const QString prefix = it.key() + '.';
		QJsonObject objProps;
		// propMap is sorted, so all properties of this object form one block
		for (auto pIt = propMap.lowerBound(prefix); pIt != propMap.constEnd() && pIt.key().startsWith(prefix); ++pIt)
		{
			const StelProperty* prop = pIt.value();
			if (prop->getTarget() != it.value() || !prop->isSynchronizable() || isExcludedFromJson(pIt.key()))
				continue;
			QJsonValue json;
			if (propertyValueToJson(prop->getMetaProp(), prop->getValue(), json))
				objProps.insert(pIt.key().mid(prefix.length()), json);
			else
				qCDebug(Property) << "StelProperty" << pIt.key() << "of type" << prop->getMetaProp().typeName() << "cannot be stored as JSON, skipping";
		}
		if (!objProps.isEmpty())
			result.insert(it.key(), objProps);
	}
	return result;
}

int StelPropertyMgr::setPropertiesFromJson(const QJsonObject &settings) const
{
	int applied = 0, failed = 0;
	for (auto it = settings.constBegin(); it != settings.constEnd(); ++it)
	{
		if (!it.value().isObject())
		{
			qCWarning(Property) << "Cannot restore" << it.key() << ": expected a JSON object with properties";
			++failed;
			continue;
		}
		const QJsonObject objProps = it.value().toObject();
		if (!registeredObjects.contains(it.key()))
		{
			qCWarning(Property) << "Cannot restore" << objProps.size() << "properties of" << it.key() << ": module not available";
			failed += objProps.size();
			continue;
		}
		for (auto pIt = objProps.constBegin(); pIt != objProps.constEnd(); ++pIt)
		{
			const QString id = it.key() + '.' + pIt.key();
			const StelProperty* prop = propMap.value(id);
			bool ok = false;
			if (!prop)
				qCWarning(Property) << "Cannot restore StelProperty" << id << ": not found";
			else if (!prop->isSynchronizable() || isExcludedFromJson(id))
				qCWarning(Property) << "Cannot restore StelProperty" << id << ": not restorable";
			else
			{
				const QVariant value = propertyValueFromJson(prop->getMetaProp(), pIt.value());
				if (!value.isValid())
					qCWarning(Property) << "Cannot restore StelProperty" << id << ": value" << pIt.value() << "does not fit type" << prop->getMetaProp().typeName();
				else if (!(ok = prop->setValue(value)))
					qCWarning(Property) << "Cannot restore StelProperty" << id << ": setting value" << pIt.value() << "failed";
			}
			ok ? ++applied : ++failed;
		}
	}
	qCInfo(Property) << "Restored" << applied << "properties from JSON," << failed << "could not be applied.";
	return failed;
}

StelPropertyProxy::StelPropertyProxy(StelProperty *prop, QObject *parent)
	: QObject(parent), prop(prop)
{
	connect(prop, &StelProperty::changed, this, &StelPropertyProxy::onPropertyChanged);
}

StelPropertyIntProxy::StelPropertyIntProxy(StelProperty *pr, QObject *parent)
	: StelPropertyProxy(pr,parent)
{
}

void StelPropertyIntProxy::onPropertyChanged(const QVariant &value)
{
	emit propertyChanged(value.toInt());
}

StelPropertyBoolProxy::StelPropertyBoolProxy(StelProperty *pr, QObject *parent)
	: StelPropertyProxy(pr,parent)
{
}

void StelPropertyBoolProxy::onPropertyChanged(const QVariant &value)
{
	emit propertyChanged(value.toBool());
}

StelPropertyDoubleProxy::StelPropertyDoubleProxy(StelProperty *pr, QObject *parent)
	: StelPropertyProxy(pr,parent)
{
}

void StelPropertyDoubleProxy::onPropertyChanged(const QVariant &value)
{
	emit propertyChanged(value.toDouble());
}

StelPropertyStringProxy::StelPropertyStringProxy(StelProperty *pr, QObject *parent)
	: StelPropertyProxy(pr,parent)
{
}

void StelPropertyStringProxy::onPropertyChanged(const QVariant &value)
{
	emit propertyChanged(value.toString());
}
