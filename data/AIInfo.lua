--
-- KorgAI skirmish AI info
--
-- shortName must be unique across installed AIs. The lobby protocol does not
-- carry an AI version in multiplayer, so the engine loads the highest version
-- of the selected shortName.
--
local infos = {
	{
		key    = 'shortName',
		value  = 'KorgAI',
		desc   = 'machine conform name.',
	},
	{
		key    = 'version',
		value  = '0.1.24',
		desc   = 'AI version.',
	},
	{
		key    = 'name',
		value  = 'KorgAI v0.1.24',
		desc   = 'human readable name.',
	},
	{
		key    = 'description',
		value  = 'KorgAI - a small custom skirmish AI written from scratch for Beyond All Reason.',
		desc   = 'tooltip.',
	},
	{
		key    = 'url',
		value  = '',
		desc   = 'URL with more detailed info about the AI',
	},
	{
		key    = 'loadSupported',
		value  = 'yes',
		desc   = 'whether this AI supports loading or not',
	},
	{
		key    = 'interfaceShortName',
		value  = 'C',
		desc   = 'the shortName of the AI interface this AI needs',
	},
	{
		key    = 'interfaceVersion',
		value  = '0.1',
		desc   = 'the minimum version of the AI interface this AI needs',
	},
}

return infos
