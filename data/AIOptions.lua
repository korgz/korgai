--
-- KorgAI lobby options.
-- The AI reads these through SkirmishAI_OptionValues_getValueByKey(); missing
-- or unknown values fall back to the defaults (hard/strongest), so the bot works
-- with old clients too.
--
local options = {
	{
		key   = 'difficulty',
		name  = 'Difficulty',
		desc  = 'How early KorgAI invests in optional tech, extra factories and strategic buildings.',
		type  = 'list',
		def   = 'hard',
		items = {
			{ key = 'easy',   name = 'Easy',   desc = 'More conservative expansion, support and army timing.' },
			{ key = 'normal', name = 'Normal', desc = 'Balanced thresholds.' },
			{ key = 'hard',   name = 'Hard (Default)', desc = 'Strongest: faster expansion/support scaling and earlier army pushes.' },
		},
	},
	{
		key   = 'factorytype',
		name  = 'Land Factory Type',
		desc  = 'Which land factory branch KorgAI builds (bots or vehicles). Auto/random mixes both across AIs.',
		type  = 'list',
		def   = 'auto',
		items = {
			{ key = 'auto',     name = 'Auto / Random', desc = 'Pick bots or vehicles based on a stable per-AI map hash.' },
			{ key = 'bots',     name = 'Bots',          desc = 'Always build bot labs (T1 and T2).' },
			{ key = 'vehicles', name = 'Vehicles',      desc = 'Always build vehicle plants (T1 and T2).' },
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
