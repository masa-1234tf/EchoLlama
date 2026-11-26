#pragma once
#include <QString>

namespace AppConfig {
	QString whisperModelPath();
	QString vadModelPath();

	bool checkModelFiles(QString* errorMessage);	
}
