#pragma once
#include "CppScripts.h"

class AgShipPlayerDeathTrigger : public CppScripts::Script
{
public:
	void OnStartup(Entity* self) override;
	void OnCollisionPhantom(Entity* self, Entity* target);
};

