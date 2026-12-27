--
-- KorgAI lobby options.
-- Difficulty is fixed to Superior (no difficulty option). The AI reads the
-- remaining options through SkirmishAI_OptionValues_getValueByKey(); missing or
-- unknown values fall back to the defaults, so the bot works with old clients.
--
local options = {
	{
		key   = 'factorytype',
		name  = 'Land Factory Type',
		desc  = 'Which land factory branch KorgAI builds. Auto defaults to bot labs (cheap constructors and core bots); vehicles can still be forced.',
		type  = 'list',
		def   = 'auto',
		items = {
			{ key = 'auto',     name = 'Auto (Bot Labs)', desc = 'Use the bot-lab branch (T1 and T2) by default.' },
			{ key = 'bots',     name = 'Bots',            desc = 'Always build bot labs (T1 and T2).' },
			{ key = 'vehicles', name = 'Vehicles',        desc = 'Always build vehicle plants (T1 and T2).' },
		},
	},
	{
		key   = 'aggression',
		name  = 'Aggression',
		desc  = 'How large an army KorgAI gathers before pushing and how far it defends from home.',
		type  = 'list',
		def   = 'normal',
		items = {
			{ key = 'defensive',  name = 'Defensive',  desc = 'Larger attack groups and wider base defence.' },
			{ key = 'normal',     name = 'Normal',     desc = 'Balanced attack timing.' },
			{ key = 'aggressive', name = 'Aggressive', desc = 'Smaller attack groups and earlier pushes.' },
		},
	},
}

return options
