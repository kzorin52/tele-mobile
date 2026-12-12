(() => {
	const nbsp = '\u00a0';
	const narrowNbsp = '\u202f';
	const matchers = ['lookup', 'best fit'];
	const roundingModes = ['ceil', 'floor', 'expand', 'trunc', 'halfCeil', 'halfFloor', 'halfExpand', 'halfTrunc', 'halfEven'];
	const roundingIncrements = [1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 2500, 5000];
	const relativeUnits = ['second', 'minute', 'hour', 'day', 'week', 'month', 'quarter', 'year'];
	const styles = ['full', 'long', 'medium', 'short'];
	const languageAliases = { iw: 'he', in: 'id', ji: 'yi', mo: 'ro', jw: 'jv' };
	const tagPattern = /^[a-z]{2,3}(?:-[a-z]{4})?(?:-(?:[a-z]{2}|\d{3}))?(?:-(?:[a-z\d]{5,8}|\d[a-z\d]{3}))*(?:-[a-wyz\d](?:-[a-z\d]{2,8})+)*(?:-x(?:-[a-z\d]{1,8})+)?$/i;
	const typePattern = /^[a-z\d]{3,8}(?:-[a-z\d]{3,8})*$/i;
	const numberingZeros = {
		latn: '0',
		arab: '\u0660',
		arabext: '\u06f0',
		deva: '\u0966',
		beng: '\u09e6',
		thai: '\u0e50',
		mymr: '\u1040',
		tibt: '\u0f20',
		khmr: '\u17e0',
		laoo: '\u0ed0',
		fullwide: '\uff10',
	};
	const currencyDigits = {
		BHD: 3, BIF: 0, CLF: 4, CLP: 0, DJF: 0, GNF: 0, IQD: 3, ISK: 0, JOD: 3, JPY: 0, KMF: 0, KRW: 0, KWD: 3,
		LYD: 3, OMR: 3, PYG: 0, RWF: 0, TND: 3, UGX: 0, UYI: 0, UYW: 4, VND: 0, VUV: 0, XAF: 0, XOF: 0, XPF: 0,
	};
	const currencySymbols = {
		USD: '$', EUR: '€', GBP: '£', JPY: '¥', CNY: 'CN¥', INR: '₹', KRW: '₩', ILS: '₪', VND: '₫', TWD: 'NT$',
		CAD: 'CA$', AUD: 'A$', BRL: 'R$', MXN: 'MX$', HKD: 'HK$', NZD: 'NZ$', XAF: 'FCFA', XOF: 'F\u202fCFA',
		XPF: 'CFPF', XCD: 'EC$', PHP: '₱',
	};
	const narrowCurrencySymbols = {
		USD: '$', CAD: '$', AUD: '$', HKD: '$', NZD: '$', TWD: '$', MXN: '$', SGD: '$', BRL: 'R$', CNY: '¥', JPY: '¥',
		RUB: '₽', UAH: '₴', KZT: '₸', TRY: '₺', PLN: 'zł', EUR: '€', GBP: '£', INR: '₹', KRW: '₩', ILS: '₪',
		VND: '₫', PHP: '₱', NGN: '₦', THB: '฿', BYN: 'р.', CZK: 'Kč', SEK: 'kr', NOK: 'kr', DKK: 'kr', GEL: '₾',
		AMD: '֏', AZN: '₼', IRR: 'ریال',
	};
	const percentSpaced = new Set(['ru', 'be', 'de', 'es', 'cs', 'sv', 'fi', 'nb', 'no', 'da', 'sk', 'bg', 'kk', 'lt', 'et', 'hr', 'sl', 'sr']);
	const minimumGrouping2 = new Set(['es', 'pl', 'bg', 'hr', 'lv', 'lt', 'et', 'sk', 'sl', 'hu']);
	const sanctionedUnits = [
		'acre', 'bit', 'byte', 'celsius', 'centimeter', 'day', 'degree', 'fahrenheit', 'fluid-ounce', 'foot', 'gallon',
		'gigabit', 'gigabyte', 'gram', 'hectare', 'hour', 'inch', 'kilobit', 'kilobyte', 'kilogram', 'kilometer',
		'liter', 'megabit', 'megabyte', 'meter', 'microsecond', 'mile', 'mile-scandinavian', 'milliliter',
		'millimeter', 'millisecond', 'minute', 'month', 'nanosecond', 'ounce', 'percent', 'petabyte', 'pound',
		'second', 'stone', 'terabit', 'terabyte', 'week', 'yard', 'year',
	];
	const unitSymbols = {
		acre: 'ac', bit: 'bit', byte: 'byte', celsius: '°C', centimeter: 'cm', day: ['day', 'days'], degree: 'deg',
		fahrenheit: '°F', 'fluid-ounce': 'fl oz', foot: 'ft', gallon: 'gal', gigabit: 'Gb', gigabyte: 'GB', gram: 'g',
		hectare: 'ha', hour: 'hr', inch: 'in', kilobit: 'kb', kilobyte: 'kB', kilogram: 'kg', kilometer: 'km',
		liter: 'L', megabit: 'Mb', megabyte: 'MB', meter: 'm', microsecond: 'μs', mile: 'mi',
		'mile-scandinavian': 'smi', milliliter: 'mL', millimeter: 'mm', millisecond: 'ms', minute: 'min',
		month: ['mth', 'mths'], nanosecond: 'ns', ounce: 'oz', percent: '%', petabyte: 'PB', pound: 'lb',
		second: 'sec', stone: 'st', terabit: 'Tb', terabyte: 'TB', week: ['wk', 'wks'], yard: 'yd',
		year: ['yr', 'yrs'],
	};
	const unitNarrow = { day: 'd', hour: 'h', minute: 'm', second: 's', week: 'w', month: 'm', year: 'y' };
	const unitPer = { second: 's', minute: 'min', hour: 'h', day: 'd', week: 'w', month: 'm', year: 'y' };
	const unitLong = {
		foot: ['foot', 'feet'], inch: ['inch', 'inches'], celsius: ['degree Celsius', 'degrees Celsius'],
		fahrenheit: ['degree Fahrenheit', 'degrees Fahrenheit'], 'mile-scandinavian': ['mile-scandinavian', 'miles-scandinavian'],
		'fluid-ounce': ['fluid ounce', 'fluid ounces'], percent: ['percent', 'percent'], stone: ['stone', 'stones'],
	};
	const unitRussian = {
		second: 'с', minute: 'мин', hour: 'ч', day: 'дн.', week: 'нед.', month: 'мес.', year: 'г.', millisecond: 'мс',
		microsecond: 'мкс', nanosecond: 'нс', byte: 'Б', kilobyte: 'кБ', megabyte: 'МБ', gigabyte: 'ГБ',
		terabyte: 'ТБ', petabyte: 'ПБ', bit: 'бит', kilobit: 'кбит', megabit: 'Мбит', gigabit: 'Гбит',
		terabit: 'Тбит', meter: 'м', kilometer: 'км', centimeter: 'см', millimeter: 'мм', gram: 'г',
		kilogram: 'кг', liter: 'л', milliliter: 'мл', hectare: 'га', degree: '°',
	};
	const two = (one, other) => ({ one, other });
	const four = (one, few, many, other) => ({ one, few, many, other });
	const unitUniversal = { second: 's', minute: 'min', hour: 'h' };
	const unitRussianLong = {
		second: four('секунда', 'секунды', 'секунд', 'секунды'),
		minute: four('минута', 'минуты', 'минут', 'минуты'),
		hour: four('час', 'часа', 'часов', 'часа'),
		day: four('день', 'дня', 'дней', 'дня'),
		week: four('неделя', 'недели', 'недель', 'недели'),
		month: four('месяц', 'месяца', 'месяцев', 'месяца'),
		year: four('год', 'года', 'лет', 'года'),
	};
	const nanNames = { ru: 'не\u00a0число', uk: 'не\u00a0число' };
	const compactData = {
		en: {
			short: [[3, '{0}K'], [6, '{0}M'], [9, '{0}B'], [12, '{0}T']],
			long: [[3, '{0} thousand'], [6, '{0} million'], [9, '{0} billion'], [12, '{0} trillion']],
		},
		ru: {
			short: [[3, '{0}\u00a0тыс.'], [6, '{0}\u00a0млн'], [9, '{0}\u00a0млрд'], [12, '{0}\u00a0трлн']],
			long: [
				[3, four('{0} тысяча', '{0} тысячи', '{0} тысяч', '{0} тысячи')],
				[6, four('{0} миллион', '{0} миллиона', '{0} миллионов', '{0} миллиона')],
				[9, four('{0} миллиард', '{0} миллиарда', '{0} миллиардов', '{0} миллиарда')],
				[12, four('{0} триллион', '{0} триллиона', '{0} триллионов', '{0} триллиона')],
			],
		},
		uk: {
			short: [[3, '{0}\u00a0тис.'], [6, '{0}\u00a0млн'], [9, '{0}\u00a0млрд'], [12, '{0}\u00a0трлн']],
			long: [
				[3, four('{0} тисяча', '{0} тисячі', '{0} тисяч', '{0} тисячі')],
				[6, four('{0} мільйон', '{0} мільйони', '{0} мільйонів', '{0} мільйона')],
				[9, four('{0} мільярд', '{0} мільярди', '{0} мільярдів', '{0} мільярда')],
				[12, four('{0} трильйон', '{0} трильйони', '{0} трильйонів', '{0} трильйона')],
			],
		},
		be: {
			short: [[3, '{0}\u00a0тыс.'], [6, '{0}\u00a0млн'], [9, '{0}\u00a0млрд'], [12, '{0}\u00a0трлн']],
			long: [
				[3, four('{0} тысяча', '{0} тысячы', '{0} тысяч', '{0} тысячы')],
				[6, four('{0} мільён', '{0} мільёны', '{0} мільёнаў', '{0} мільёна')],
				[9, four('{0} мільярд', '{0} мільярды', '{0} мільярдаў', '{0} мільярда')],
				[12, four('{0} трыльён', '{0} трыльёны', '{0} трыльёнаў', '{0} трыльёна')],
			],
		},
		de: {
			short: [[6, '{0}\u00a0Mio.'], [9, '{0}\u00a0Mrd.'], [12, '{0}\u00a0Bio.']],
			long: [
				[3, '{0} Tausend'],
				[6, two('{0} Million', '{0} Millionen')],
				[9, two('{0} Milliarde', '{0} Milliarden')],
				[12, two('{0} Billion', '{0} Billionen')],
			],
		},
		fr: {
			short: [[3, '{0}\u00a0k'], [6, '{0}\u00a0M'], [9, '{0}\u00a0Md'], [12, '{0}\u00a0Bn']],
			long: [
				[3, '{0} mille'],
				[6, two('{0} million', '{0} millions')],
				[9, two('{0} milliard', '{0} milliards')],
				[12, two('{0} billion', '{0} billions')],
			],
		},
		es: {
			short: [[3, '{0}\u00a0mil'], [6, '{0}\u00a0M'], [9, '{0}\u00a0mil\u00a0M'], [12, '{0}\u00a0B']],
			long: [
				[3, '{0} mil'],
				[6, two('{0} millón', '{0} millones')],
				[9, '{0} mil millones'],
				[12, two('{0} billón', '{0} billones')],
			],
		},
		it: {
			short: [[6, '{0}\u00a0Mln'], [9, '{0}\u00a0Mrd'], [12, '{0}\u00a0Bln']],
			long: [
				[3, two('mille', '{0} mila')],
				[6, two('{0} milione', '{0} milioni')],
				[9, two('{0} miliardo', '{0} miliardi')],
				[12, two('{0} bilione', '{0} bilioni')],
			],
		},
		pt: {
			short: [[3, '{0}\u00a0mil'], [6, '{0}\u00a0mi'], [9, '{0}\u00a0bi'], [12, '{0}\u00a0tri']],
			long: [
				[3, '{0} mil'],
				[6, two('{0} milhão', '{0} milhões')],
				[9, two('{0} bilhão', '{0} bilhões')],
				[12, two('{0} trilhão', '{0} trilhões')],
			],
		},
		pl: {
			short: [[3, '{0}\u00a0tys.'], [6, '{0}\u00a0mln'], [9, '{0}\u00a0mld'], [12, '{0}\u00a0bln']],
			long: [
				[3, four('{0} tysiąc', '{0} tysiące', '{0} tysięcy', '{0} tysiąca')],
				[6, four('{0} milion', '{0} miliony', '{0} milionów', '{0} miliona')],
				[9, four('{0} miliard', '{0} miliardy', '{0} miliardów', '{0} miliarda')],
				[12, four('{0} bilion', '{0} biliony', '{0} bilionów', '{0} biliona')],
			],
		},
		cs: {
			short: [[3, '{0}\u00a0tis.'], [6, '{0}\u00a0mil.'], [9, '{0}\u00a0mld.'], [12, '{0}\u00a0bil.']],
			long: [
				[3, four('{0} tisíc', '{0} tisíce', '{0} tisíce', '{0} tisíc')],
				[6, four('{0} milion', '{0} miliony', '{0} milionu', '{0} milionů')],
				[9, four('{0} miliarda', '{0} miliardy', '{0} miliardy', '{0} miliard')],
				[12, four('{0} bilion', '{0} biliony', '{0} bilionu', '{0} bilionů')],
			],
		},
		tr: {
			short: [[3, '{0}\u00a0B'], [6, '{0}\u00a0Mn'], [9, '{0}\u00a0Mr'], [12, '{0}\u00a0Tn']],
			long: [[3, '{0} bin'], [6, '{0} milyon'], [9, '{0} milyar'], [12, '{0} trilyon']],
		},
		nl: {
			short: [[3, '{0}K'], [6, '{0}\u00a0mln.'], [9, '{0}\u00a0mld.'], [12, '{0}\u00a0bln.']],
			long: [[3, '{0} duizend'], [6, '{0} miljoen'], [9, '{0} miljard'], [12, '{0} biljoen']],
		},
		sv: {
			short: [[3, '{0}\u00a0tn'], [6, '{0}\u00a0mn'], [9, '{0}\u00a0md'], [12, '{0}\u00a0bn']],
			long: [
				[3, '{0} tusen'],
				[6, two('{0} miljon', '{0} miljoner')],
				[9, two('{0} miljard', '{0} miljarder')],
				[12, two('{0} biljon', '{0} biljoner')],
			],
		},
		id: {
			short: [[3, '{0}\u00a0rb'], [6, '{0}\u00a0jt'], [9, '{0}\u00a0M'], [12, '{0}\u00a0T']],
			long: [[3, '{0} ribu'], [6, '{0} juta'], [9, '{0} miliar'], [12, '{0} triliun']],
		},
		ja: { short: [[4, '{0}万'], [8, '{0}億'], [12, '{0}兆'], [16, '{0}京']] },
		zh: { short: [[4, '{0}万'], [8, '{0}亿'], [12, '{0}万亿']] },
		ko: { short: [[3, '{0}천'], [4, '{0}만'], [8, '{0}억'], [12, '{0}조'], [16, '{0}경']] },
		ar: { short: [[3, '{0}\u00a0ألف'], [6, '{0}\u00a0مليون'], [9, '{0}\u00a0مليار'], [12, '{0}\u00a0ترليون']] },
		fa: { short: [[3, '{0}\u00a0هزار'], [6, '{0}\u00a0میلیون'], [9, '{0}\u00a0میلیارد'], [12, '{0}\u00a0تریلیون']] },
	};
	const relativeData = {
		en: {
			future: 'in {0}',
			past: '{0} ago',
			long: {
				second: two('second', 'seconds'), minute: two('minute', 'minutes'), hour: two('hour', 'hours'),
				day: two('day', 'days'), week: two('week', 'weeks'), month: two('month', 'months'),
				quarter: two('quarter', 'quarters'), year: two('year', 'years'),
			},
			short: {
				second: 'sec.', minute: 'min.', hour: 'hr.', day: two('day', 'days'), week: 'wk.', month: 'mo.',
				quarter: two('qtr.', 'qtrs.'), year: 'yr.',
			},
			narrow: {
				future: 'in {0}',
				past: '{0} ago',
				joiner: '',
				units: { second: 's', minute: 'm', hour: 'h', day: 'd', week: 'w', month: 'mo', quarter: 'q', year: 'y' },
			},
		},
		ru: {
			future: 'через {0}',
			past: '{0} назад',
			long: {
				second: four('секунду', 'секунды', 'секунд', 'секунды'),
				minute: four('минуту', 'минуты', 'минут', 'минуты'),
				hour: four('час', 'часа', 'часов', 'часа'),
				day: four('день', 'дня', 'дней', 'дня'),
				week: four('неделю', 'недели', 'недель', 'недели'),
				month: four('месяц', 'месяца', 'месяцев', 'месяца'),
				quarter: four('квартал', 'квартала', 'кварталов', 'квартала'),
				year: four('год', 'года', 'лет', 'года'),
			},
			short: {
				second: 'сек.', minute: 'мин.', hour: 'ч', day: 'дн.', week: 'нед.', month: 'мес.', quarter: 'кв.',
				year: four('г.', 'г.', 'л.', 'г.'),
			},
			narrow: {
				future: '+{0}',
				past: '-{0}',
				joiner: ' ',
				units: {
					second: 'с', minute: 'мин', hour: 'ч', day: 'дн.', week: 'нед.', month: 'мес.', quarter: 'кв.',
					year: four('г.', 'г.', 'л.', 'г.'),
				},
			},
		},
		uk: {
			future: 'через {0}',
			past: '{0} тому',
			long: {
				second: four('секунду', 'секунди', 'секунд', 'секунди'),
				minute: four('хвилину', 'хвилини', 'хвилин', 'хвилини'),
				hour: four('годину', 'години', 'годин', 'години'),
				day: four('день', 'дні', 'днів', 'дня'),
				week: four('тиждень', 'тижні', 'тижнів', 'тижня'),
				month: four('місяць', 'місяці', 'місяців', 'місяця'),
				quarter: four('квартал', 'квартали', 'кварталів', 'кварталу'),
				year: four('рік', 'роки', 'років', 'року'),
			},
		},
		be: {
			future: 'праз {0}',
			past: '{0} таму',
			long: {
				second: four('секунду', 'секунды', 'секунд', 'секунды'),
				minute: four('хвіліну', 'хвіліны', 'хвілін', 'хвіліны'),
				hour: four('гадзіну', 'гадзіны', 'гадзін', 'гадзіны'),
				day: four('дзень', 'дні', 'дзён', 'дня'),
				week: four('тыдзень', 'тыдні', 'тыдняў', 'тыдня'),
				month: four('месяц', 'месяцы', 'месяцаў', 'месяца'),
				quarter: four('квартал', 'кварталы', 'кварталаў', 'квартала'),
				year: four('год', 'гады', 'гадоў', 'года'),
			},
		},
		de: {
			future: 'in {0}',
			past: 'vor {0}',
			long: {
				second: two('Sekunde', 'Sekunden'), minute: two('Minute', 'Minuten'), hour: two('Stunde', 'Stunden'),
				day: two('Tag', 'Tagen'), week: two('Woche', 'Wochen'), month: two('Monat', 'Monaten'),
				quarter: two('Quartal', 'Quartalen'), year: two('Jahr', 'Jahren'),
			},
		},
		fr: {
			future: 'dans {0}',
			past: 'il y a {0}',
			long: {
				second: two('seconde', 'secondes'), minute: two('minute', 'minutes'), hour: two('heure', 'heures'),
				day: two('jour', 'jours'), week: two('semaine', 'semaines'), month: 'mois',
				quarter: two('trimestre', 'trimestres'), year: two('an', 'ans'),
			},
		},
		es: {
			future: 'dentro de {0}',
			past: 'hace {0}',
			long: {
				second: two('segundo', 'segundos'), minute: two('minuto', 'minutos'), hour: two('hora', 'horas'),
				day: two('día', 'días'), week: two('semana', 'semanas'), month: two('mes', 'meses'),
				quarter: two('trimestre', 'trimestres'), year: two('año', 'años'),
			},
		},
		it: {
			future: 'tra {0}',
			past: '{0} fa',
			long: {
				second: two('secondo', 'secondi'), minute: two('minuto', 'minuti'), hour: two('ora', 'ore'),
				day: two('giorno', 'giorni'), week: two('settimana', 'settimane'), month: two('mese', 'mesi'),
				quarter: two('trimestre', 'trimestri'), year: two('anno', 'anni'),
			},
		},
		pt: {
			future: 'em {0}',
			past: 'há {0}',
			long: {
				second: two('segundo', 'segundos'), minute: two('minuto', 'minutos'), hour: two('hora', 'horas'),
				day: two('dia', 'dias'), week: two('semana', 'semanas'), month: two('mês', 'meses'),
				quarter: two('trimestre', 'trimestres'), year: two('ano', 'anos'),
			},
		},
		pl: {
			future: 'za {0}',
			past: '{0} temu',
			long: {
				second: four('sekundę', 'sekundy', 'sekund', 'sekundy'),
				minute: four('minutę', 'minuty', 'minut', 'minuty'),
				hour: four('godzinę', 'godziny', 'godzin', 'godziny'),
				day: four('dzień', 'dni', 'dni', 'dnia'),
				week: four('tydzień', 'tygodnie', 'tygodni', 'tygodnia'),
				month: four('miesiąc', 'miesiące', 'miesięcy', 'miesiąca'),
				quarter: four('kwartał', 'kwartały', 'kwartałów', 'kwartału'),
				year: four('rok', 'lata', 'lat', 'roku'),
			},
		},
		cs: {
			future: 'za {0}',
			past: 'před {0}',
			long: {
				second: four('sekundu', 'sekundy', 'sekundy', 'sekund'),
				minute: four('minutu', 'minuty', 'minuty', 'minut'),
				hour: four('hodinu', 'hodiny', 'hodiny', 'hodin'),
				day: four('den', 'dny', 'dne', 'dní'),
				week: four('týden', 'týdny', 'týdne', 'týdnů'),
				month: four('měsíc', 'měsíce', 'měsíce', 'měsíců'),
				quarter: 'čtvrtletí',
				year: four('rok', 'roky', 'roku', 'let'),
			},
			pastLong: {
				second: four('sekundou', 'sekundami', 'sekundy', 'sekundami'),
				minute: four('minutou', 'minutami', 'minuty', 'minutami'),
				hour: four('hodinou', 'hodinami', 'hodiny', 'hodinami'),
				day: four('dnem', 'dny', 'dne', 'dny'),
				week: four('týdnem', 'týdny', 'týdne', 'týdny'),
				month: four('měsícem', 'měsíci', 'měsíce', 'měsíci'),
				quarter: 'čtvrtletím',
				year: four('rokem', 'lety', 'roku', 'lety'),
			},
		},
		tr: {
			future: '{0} sonra',
			past: '{0} önce',
			long: { second: 'saniye', minute: 'dakika', hour: 'saat', day: 'gün', week: 'hafta', month: 'ay', quarter: 'çeyrek', year: 'yıl' },
		},
		nl: {
			future: 'over {0}',
			past: '{0} geleden',
			long: {
				second: two('seconde', 'seconden'), minute: two('minuut', 'minuten'), hour: 'uur',
				day: two('dag', 'dagen'), week: two('week', 'weken'), month: two('maand', 'maanden'),
				quarter: two('kwartaal', 'kwartalen'), year: 'jaar',
			},
		},
		sv: {
			future: 'om {0}',
			past: 'för {0} sedan',
			long: {
				second: two('sekund', 'sekunder'), minute: two('minut', 'minuter'), hour: two('timme', 'timmar'),
				day: two('dag', 'dagar'), week: two('vecka', 'veckor'), month: two('månad', 'månader'),
				quarter: 'kvartal', year: 'år',
			},
		},
		id: {
			future: 'dalam {0}',
			past: '{0} yang lalu',
			long: { second: 'detik', minute: 'menit', hour: 'jam', day: 'hari', week: 'minggu', month: 'bulan', quarter: 'kuartal', year: 'tahun' },
		},
		ja: {
			future: '{0}後',
			past: '{0}前',
			long: { second: '秒', minute: '分', hour: '時間', day: '日', week: '週間', month: 'か月', quarter: '四半期', year: '年' },
		},
		zh: {
			joiner: '',
			future: '{0}后',
			past: '{0}前',
			long: { second: '秒钟', minute: '分钟', hour: '小时', day: '天', week: '周', month: '个月', quarter: '个季度', year: '年' },
		},
		ko: {
			joiner: '',
			future: '{0} 후',
			past: '{0} 전',
			long: { second: '초', minute: '분', hour: '시간', day: '일', week: '주', month: '개월', quarter: '분기', year: '년' },
		},
	};
	const list = (pair, start, middle, end) => ({ two: pair, start, middle, end });
	const listData = {
		en: {
			conjunction: { long: list('{0} and {1}', '{0}, {1}', '{0}, {1}', '{0}, and {1}'), short: list('{0} & {1}', '{0}, {1}', '{0}, {1}', '{0}, & {1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
			disjunction: { long: list('{0} or {1}', '{0}, {1}', '{0}, {1}', '{0}, or {1}') },
			unit: { long: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}'), narrow: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		ru: {
			conjunction: { long: list('{0} и {1}', '{0}, {1}', '{0}, {1}', '{0} и {1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
			disjunction: { long: list('{0} или {1}', '{0}, {1}', '{0}, {1}', '{0} или {1}') },
			unit: { long: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		uk: {
			conjunction: { long: list('{0} і {1}', '{0}, {1}', '{0}, {1}', '{0} і {1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
			disjunction: { long: list('{0} або {1}', '{0}, {1}', '{0}, {1}', '{0} або {1}') },
			unit: { long: list('{0} і {1}', '{0}, {1}', '{0}, {1}', '{0} і {1}') },
		},
		be: {
			conjunction: { long: list('{0} і {1}', '{0}, {1}', '{0}, {1}', '{0} і {1}') },
			disjunction: { long: list('{0} ці {1}', '{0}, {1}', '{0}, {1}', '{0} ці {1}') },
			unit: { long: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		de: {
			conjunction: { long: list('{0} und {1}', '{0}, {1}', '{0}, {1}', '{0} und {1}') },
			disjunction: { long: list('{0} oder {1}', '{0}, {1}', '{0}, {1}', '{0} oder {1}') },
			unit: { long: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0} und {1}') },
		},
		fr: {
			conjunction: { long: list('{0} et {1}', '{0}, {1}', '{0}, {1}', '{0} et {1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
			disjunction: { long: list('{0} ou {1}', '{0}, {1}', '{0}, {1}', '{0} ou {1}') },
			unit: { long: list('{0} et {1}', '{0}, {1}', '{0}, {1}', '{0} et {1}'), narrow: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		es: {
			conjunction: { long: list('{0} y {1}', '{0}, {1}', '{0}, {1}', '{0} y {1}') },
			disjunction: { long: list('{0} o {1}', '{0}, {1}', '{0}, {1}', '{0} o {1}') },
			unit: { long: list('{0} y {1}', '{0}, {1}', '{0}, {1}', '{0} y {1}'), short: list('{0} y {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}'), narrow: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		it: {
			conjunction: { long: list('{0} e {1}', '{0}, {1}', '{0}, {1}', '{0} e {1}') },
			disjunction: { long: list('{0} o {1}', '{0}, {1}', '{0}, {1}', '{0} o {1}') },
			unit: { long: list('{0} e {1}', '{0}, {1}', '{0}, {1}', '{0} e {1}'), narrow: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		pt: {
			conjunction: { long: list('{0} e {1}', '{0}, {1}', '{0}, {1}', '{0} e {1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
			disjunction: { long: list('{0} ou {1}', '{0}, {1}', '{0}, {1}', '{0} ou {1}') },
			unit: { long: list('{0} e {1}', '{0}, {1}', '{0}, {1}', '{0} e {1}'), narrow: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		pl: {
			conjunction: { long: list('{0} i {1}', '{0}, {1}', '{0}, {1}', '{0} i {1}') },
			disjunction: { long: list('{0} lub {1}', '{0}, {1}', '{0}, {1}', '{0} lub {1}') },
			unit: { long: list('{0} i {1}', '{0}, {1}', '{0}, {1}', '{0} i {1}') },
		},
		cs: {
			conjunction: { long: list('{0} a\u00a0{1}', '{0}, {1}', '{0}, {1}', '{0} a\u00a0{1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
			disjunction: { long: list('{0} nebo {1}', '{0}, {1}', '{0}, {1}', '{0} nebo {1}') },
			unit: { long: list('{0} a\u00a0{1}', '{0}, {1}', '{0}, {1}', '{0} a\u00a0{1}'), short: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0} a\u00a0{1}'), narrow: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		tr: {
			conjunction: { long: list('{0} ve {1}', '{0}, {1}', '{0}, {1}', '{0} ve {1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
			disjunction: { long: list('{0} veya {1}', '{0}, {1}', '{0}, {1}', '{0} veya {1}') },
			unit: { long: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		ar: {
			conjunction: { long: list('{0} و{1}', '{0} و{1}', '{0} و{1}', '{0} و{1}') },
			disjunction: { long: list('{0} أو {1}', '{0} أو {1}', '{0} أو {1}', '{0} أو {1}') },
			unit: { long: list('{0} و{1}', '{0}، و{1}', '{0}، و{1}', '{0}، و{1}'), narrow: list('{0} و{1}', '{0} و{1}', '{0} و{1}', '{0} و{1}') },
		},
		ja: {
			conjunction: { long: list('{0}、{1}', '{0}、{1}', '{0}、{1}', '{0}、{1}') },
			disjunction: { long: list('{0}または{1}', '{0}、{1}', '{0}、{1}', '{0}、または{1}') },
			unit: { long: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}'), narrow: list('{0}{1}', '{0}{1}', '{0}{1}', '{0}{1}') },
		},
		zh: {
			conjunction: { long: list('{0}和{1}', '{0}、{1}', '{0}、{1}', '{0}和{1}'), narrow: list('{0}、{1}', '{0}、{1}', '{0}、{1}', '{0}、{1}') },
			disjunction: { long: list('{0}或{1}', '{0}、{1}', '{0}、{1}', '{0}或{1}') },
			unit: { long: list('{0}{1}', '{0}{1}', '{0}{1}', '{0}{1}') },
		},
		ko: {
			conjunction: { long: list('{0} 및 {1}', '{0}, {1}', '{0}, {1}', '{0} 및 {1}') },
			disjunction: { long: list('{0} 또는 {1}', '{0}, {1}', '{0}, {1}', '{0} 또는 {1}') },
			unit: { long: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		fa: {
			conjunction: { long: list('{0} و {1}', '{0}،\u200f {1}', '{0}،\u200f {1}', '{0}، و {1}'), narrow: list('{0}،\u200f {1}', '{0}،\u200f {1}', '{0}،\u200f {1}', '{0}،\u200f {1}') },
			disjunction: { long: list('{0} یا {1}', '{0}،\u200f {1}', '{0}،\u200f {1}', '{0}، یا {1}') },
			unit: { long: list('{0} و {1}', '{0}،\u200f {1}', '{0}،\u200f {1}', '{0}، و {1}'), short: list('{0}،\u200f {1}', '{0}،\u200f {1}', '{0}،\u200f {1}', '{0}، و {1}'), narrow: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
		id: {
			conjunction: { long: list('{0} dan {1}', '{0}, {1}', '{0}, {1}', '{0}, dan {1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
			disjunction: { long: list('{0} atau {1}', '{0}, {1}', '{0}, {1}', '{0}, atau {1}') },
			unit: { long: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
		},
		nl: {
			conjunction: { long: list('{0} en {1}', '{0}, {1}', '{0}, {1}', '{0} en {1}'), short: list('{0} & {1}', '{0}, {1}', '{0}, {1}', '{0} & {1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
			disjunction: { long: list('{0} of {1}', '{0}, {1}', '{0}, {1}', '{0} of {1}') },
			unit: { long: list('{0} en {1}', '{0}, {1}', '{0}, {1}', '{0} en {1}'), short: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
		},
		sv: {
			conjunction: { long: list('{0} och {1}', '{0}, {1}', '{0}, {1}', '{0} och {1}'), narrow: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}') },
			disjunction: { long: list('{0} eller {1}', '{0}, {1}', '{0}, {1}', '{0} eller {1}') },
			unit: { long: list('{0}, {1}', '{0}, {1}', '{0}, {1}', '{0}, {1}'), narrow: list('{0} {1}', '{0} {1}', '{0} {1}', '{0} {1}') },
		},
	};
	const relativeAuto = {
		en: {
			second: { 0: 'now' },
			minute: { 0: 'this minute' },
			hour: { 0: 'this hour' },
			day: { '-1': 'yesterday', 0: 'today', 1: 'tomorrow' },
			week: { '-1': 'last week', 0: 'this week', 1: 'next week' },
			month: { '-1': 'last month', 0: 'this month', 1: 'next month' },
			quarter: { '-1': 'last quarter', 0: 'this quarter', 1: 'next quarter' },
			year: { '-1': 'last year', 0: 'this year', 1: 'next year' },
		},
		ru: {
			second: { 0: 'сейчас' },
			minute: { 0: 'в эту минуту' },
			hour: { 0: 'в этот час' },
			day: { '-2': 'позавчера', '-1': 'вчера', 0: 'сегодня', 1: 'завтра', 2: 'послезавтра' },
			week: { '-1': 'на прошлой неделе', 0: 'на этой неделе', 1: 'на следующей неделе' },
			month: { '-1': 'в прошлом месяце', 0: 'в этом месяце', 1: 'в следующем месяце' },
			quarter: { '-1': 'в прошлом квартале', 0: 'в текущем квартале', 1: 'в следующем квартале' },
			year: { '-1': 'в прошлом году', 0: 'в этом году', 1: 'в следующем году' },
		},
		uk: {
			second: { 0: 'зараз' },
			minute: { 0: 'цієї хвилини' },
			hour: { 0: 'цієї години' },
			day: { '-2': 'позавчора', '-1': 'учора', 0: 'сьогодні', 1: 'завтра', 2: 'післязавтра' },
			week: { '-1': 'минулого тижня', 0: 'цього тижня', 1: 'наступного тижня' },
			month: { '-1': 'минулого місяця', 0: 'цього місяця', 1: 'наступного місяця' },
			quarter: { '-1': 'минулого кварталу', 0: 'цього кварталу', 1: 'наступного кварталу' },
			year: { '-1': 'минулого року', 0: 'цього року', 1: 'наступного року' },
		},
		be: {
			second: { 0: 'цяпер' },
			minute: { 0: 'у гэту хвіліну' },
			hour: { 0: 'у гэту гадзіну' },
			day: { '-2': 'пазаўчора', '-1': 'учора', 0: 'сёння', 1: 'заўтра', 2: 'паслязаўтра' },
			week: { '-1': 'на мінулым тыдні', 0: 'на гэтым тыдні', 1: 'на наступным тыдні' },
			month: { '-1': 'у мінулым месяцы', 0: 'у гэтым месяцы', 1: 'у наступным месяцы' },
			quarter: { '-1': 'у мінулым квартале', 0: 'у гэтым квартале', 1: 'у наступным квартале' },
			year: { '-1': 'летась', 0: 'сёлета', 1: 'у наступным годзе' },
		},
		de: {
			second: { 0: 'jetzt' },
			minute: { 0: 'in dieser Minute' },
			hour: { 0: 'in dieser Stunde' },
			day: { '-2': 'vorgestern', '-1': 'gestern', 0: 'heute', 1: 'morgen', 2: 'übermorgen' },
			week: { '-1': 'letzte Woche', 0: 'diese Woche', 1: 'nächste Woche' },
			month: { '-1': 'letzten Monat', 0: 'diesen Monat', 1: 'nächsten Monat' },
			quarter: { '-1': 'letztes Quartal', 0: 'dieses Quartal', 1: 'nächstes Quartal' },
			year: { '-1': 'letztes Jahr', 0: 'dieses Jahr', 1: 'nächstes Jahr' },
		},
		fr: {
			second: { 0: 'maintenant' },
			minute: { 0: 'cette minute-ci' },
			hour: { 0: 'cette heure-ci' },
			day: { '-2': 'avant-hier', '-1': 'hier', 0: 'aujourd’hui', 1: 'demain', 2: 'après-demain' },
			week: { '-1': 'la semaine dernière', 0: 'cette semaine', 1: 'la semaine prochaine' },
			month: { '-1': 'le mois dernier', 0: 'ce mois-ci', 1: 'le mois prochain' },
			quarter: { '-1': 'le trimestre dernier', 0: 'ce trimestre', 1: 'le trimestre prochain' },
			year: { '-1': 'l’année dernière', 0: 'cette année', 1: 'l’année prochaine' },
		},
		es: {
			second: { 0: 'ahora' },
			minute: { 0: 'este minuto' },
			hour: { 0: 'esta hora' },
			day: { '-2': 'anteayer', '-1': 'ayer', 0: 'hoy', 1: 'mañana', 2: 'pasado mañana' },
			week: { '-1': 'la semana pasada', 0: 'esta semana', 1: 'la próxima semana' },
			month: { '-1': 'el mes pasado', 0: 'este mes', 1: 'el próximo mes' },
			quarter: { '-1': 'el trimestre pasado', 0: 'este trimestre', 1: 'el próximo trimestre' },
			year: { '-1': 'el año pasado', 0: 'este año', 1: 'el próximo año' },
		},
		it: {
			second: { 0: 'ora' },
			minute: { 0: 'questo minuto' },
			hour: { 0: 'quest’ora' },
			day: { '-2': 'l’altro ieri', '-1': 'ieri', 0: 'oggi', 1: 'domani', 2: 'dopodomani' },
			week: { '-1': 'settimana scorsa', 0: 'questa settimana', 1: 'settimana prossima' },
			month: { '-1': 'mese scorso', 0: 'questo mese', 1: 'mese prossimo' },
			quarter: { '-1': 'trimestre scorso', 0: 'questo trimestre', 1: 'trimestre prossimo' },
			year: { '-1': 'anno scorso', 0: 'quest’anno', 1: 'anno prossimo' },
		},
		pt: {
			second: { 0: 'agora' },
			minute: { 0: 'este minuto' },
			hour: { 0: 'esta hora' },
			day: { '-2': 'anteontem', '-1': 'ontem', 0: 'hoje', 1: 'amanhã', 2: 'depois de amanhã' },
			week: { '-1': 'semana passada', 0: 'esta semana', 1: 'próxima semana' },
			month: { '-1': 'mês passado', 0: 'este mês', 1: 'próximo mês' },
			quarter: { '-1': 'último trimestre', 0: 'este trimestre', 1: 'próximo trimestre' },
			year: { '-1': 'ano passado', 0: 'este ano', 1: 'próximo ano' },
		},
		pl: {
			second: { 0: 'teraz' },
			minute: { 0: 'ta minuta' },
			hour: { 0: 'ta godzina' },
			day: { '-2': 'przedwczoraj', '-1': 'wczoraj', 0: 'dzisiaj', 1: 'jutro', 2: 'pojutrze' },
			week: { '-1': 'w zeszłym tygodniu', 0: 'w tym tygodniu', 1: 'w przyszłym tygodniu' },
			month: { '-1': 'w zeszłym miesiącu', 0: 'w tym miesiącu', 1: 'w przyszłym miesiącu' },
			quarter: { '-1': 'w zeszłym kwartale', 0: 'w tym kwartale', 1: 'w przyszłym kwartale' },
			year: { '-1': 'w zeszłym roku', 0: 'w tym roku', 1: 'w przyszłym roku' },
		},
		cs: {
			second: { 0: 'nyní' },
			minute: { 0: 'tuto minutu' },
			hour: { 0: 'tuto hodinu' },
			day: { '-2': 'předevčírem', '-1': 'včera', 0: 'dnes', 1: 'zítra', 2: 'pozítří' },
			week: { '-1': 'minulý týden', 0: 'tento týden', 1: 'příští týden' },
			month: { '-1': 'minulý měsíc', 0: 'tento měsíc', 1: 'příští měsíc' },
			quarter: { '-1': 'minulé čtvrtletí', 0: 'toto čtvrtletí', 1: 'příští čtvrtletí' },
			year: { '-1': 'minulý rok', 0: 'tento rok', 1: 'příští rok' },
		},
		tr: {
			second: { 0: 'şimdi' },
			minute: { 0: 'bu dakika' },
			hour: { 0: 'bu saat' },
			day: { '-2': 'evvelsi gün', '-1': 'dün', 0: 'bugün', 1: 'yarın', 2: 'öbür gün' },
			week: { '-1': 'geçen hafta', 0: 'bu hafta', 1: 'gelecek hafta' },
			month: { '-1': 'geçen ay', 0: 'bu ay', 1: 'gelecek ay' },
			quarter: { '-1': 'geçen çeyrek', 0: 'bu çeyrek', 1: 'gelecek çeyrek' },
			year: { '-1': 'geçen yıl', 0: 'bu yıl', 1: 'gelecek yıl' },
		},
		ja: {
			second: { 0: '今' },
			day: { '-2': '一昨日', '-1': '昨日', 0: '今日', 1: '明日', 2: '明後日' },
			week: { '-1': '先週', 0: '今週', 1: '来週' },
			month: { '-1': '先月', 0: '今月', 1: '来月' },
			quarter: { '-1': '前四半期', 0: '今四半期', 1: '翌四半期' },
			year: { '-1': '昨年', 0: '今年', 1: '来年' },
		},
		zh: {
			second: { 0: '现在' },
			minute: { 0: '此刻' },
			hour: { 0: '这一时间 / 此时' },
			day: { '-2': '前天', '-1': '昨天', 0: '今天', 1: '明天', 2: '后天' },
			week: { '-1': '上周', 0: '本周', 1: '下周' },
			month: { '-1': '上个月', 0: '本月', 1: '下个月' },
			quarter: { '-1': '上季度', 0: '本季度', 1: '下季度' },
			year: { '-1': '去年', 0: '今年', 1: '明年' },
		},
		ko: {
			second: { 0: '지금' },
			minute: { 0: '현재 분' },
			hour: { 0: '현재 시간' },
			day: { '-2': '그저께', '-1': '어제', 0: '오늘', 1: '내일', 2: '모레' },
			week: { '-1': '지난주', 0: '이번 주', 1: '다음 주' },
			month: { '-1': '지난달', 0: '이번 달', 1: '다음 달' },
			quarter: { '-1': '지난 분기', 0: '이번 분기', 1: '다음 분기' },
			year: { '-1': '작년', 0: '올해', 1: '내년' },
		},
		id: {
			second: { 0: 'sekarang' },
			minute: { 0: 'menit ini' },
			hour: { 0: 'jam ini' },
			day: { '-2': 'kemarin dulu', '-1': 'kemarin', 0: 'hari ini', 1: 'besok', 2: 'lusa' },
			week: { '-1': 'minggu lalu', 0: 'minggu ini', 1: 'minggu depan' },
			month: { '-1': 'bulan lalu', 0: 'bulan ini', 1: 'bulan depan' },
			quarter: { '-1': 'Kuartal lalu', 0: 'kuartal ini', 1: 'kuartal berikutnya' },
			year: { '-1': 'tahun lalu', 0: 'tahun ini', 1: 'tahun depan' },
		},
		nl: {
			second: { 0: 'nu' },
			minute: { 0: 'binnen een minuut' },
			hour: { 0: 'binnen een uur' },
			day: { '-2': 'eergisteren', '-1': 'gisteren', 0: 'vandaag', 1: 'morgen', 2: 'overmorgen' },
			week: { '-1': 'vorige week', 0: 'deze week', 1: 'volgende week' },
			month: { '-1': 'vorige maand', 0: 'deze maand', 1: 'volgende maand' },
			quarter: { '-1': 'vorig kwartaal', 0: 'dit kwartaal', 1: 'volgend kwartaal' },
			year: { '-1': 'vorig jaar', 0: 'dit jaar', 1: 'volgend jaar' },
		},
		sv: {
			second: { 0: 'nu' },
			minute: { 0: 'denna minut' },
			hour: { 0: 'denna timme' },
			day: { '-2': 'i förrgår', '-1': 'i går', 0: 'i dag', 1: 'i morgon', 2: 'i övermorgon' },
			week: { '-1': 'förra veckan', 0: 'denna vecka', 1: 'nästa vecka' },
			month: { '-1': 'förra månaden', 0: 'den här månaden', 1: 'nästa månad' },
			quarter: { '-1': 'förra kvartalet', 0: 'detta kvartal', 1: 'nästa kvartal' },
			year: { '-1': 'förra året', 0: 'i år', 1: 'nästa år' },
		},
	};
	const dateTimeGlue = {
		en: [' at ', ', '], ru: [' в ', ', '], uk: [' о ', ', '], be: [' у ', ', '], de: [' um ', ', '],
		fr: [' à ', ' '], es: [' a las ', ', '], it: [' alle ore ', ', '], pt: [' às ', ', '], pl: [' ', ', '],
		cs: [' v ', ' '], tr: [' ', ' '], nl: [' om ', ', '], sv: [' ', ' '], id: [' pukul ', ', '],
		ja: [' ', ' '], zh: [' ', ' '], ko: [' ', ' '], ar: [' في ', '، '], fa: [', ساعت ', '،\u200f '],
	};
	const hourSuffixes = { de: ' Uhr', fr: ' h', ja: '時' };
	const rangeSeparators = { en: '\u2009–\u2009', ru: '–', uk: '–', be: '–', ja: '～', zh: '–', ko: ' ~ ' };
	const eraNames = {
		en: { long: ['Before Christ', 'Anno Domini'], short: ['BC', 'AD'], narrow: ['B', 'A'] },
		ru: { long: ['до Рождества Христова', 'от Рождества Христова'], short: ['до н. э.', 'н. э.'], narrow: ['до н.э.', 'н.э.'] },
		uk: { long: ['до нашої ери', 'нашої ери'], short: ['до н. е.', 'н. е.'], narrow: ['до н.е.', 'н.е.'] },
		de: { long: ['v. Chr.', 'n. Chr.'], short: ['v. Chr.', 'n. Chr.'], narrow: ['v. Chr.', 'n. Chr.'] },
		fr: { long: ['avant Jésus-Christ', 'après Jésus-Christ'], short: ['av. J.-C.', 'ap. J.-C.'], narrow: ['av. J.-C.', 'ap. J.-C.'] },
		es: { long: ['antes de Cristo', 'después de Cristo'], short: ['a. C.', 'd. C.'], narrow: ['a. C.', 'd. C.'] },
	};
	const utcNames = {
		en: 'Coordinated Universal Time', ru: 'Всемирное координированное время', uk: 'за всесвітнім координованим часом',
		be: 'Універсальны каардынаваны час', de: 'Koordinierte Weltzeit', fr: 'temps universel coordonné',
		es: 'tiempo universal coordinado', it: 'Tempo coordinato universale', pt: 'Horário Universal Coordenado',
		pl: 'uniwersalny czas koordynowany', cs: 'koordinovaný světový čas', tr: 'Eş Güdümlü Evrensel Zaman',
		nl: 'gecoördineerde wereldtijd', sv: 'koordinerad universell tid', ja: '協定世界時', zh: '协调世界时', ko: '협정 세계시',
	};
	const utcZones = ['UTC', 'ETC/UTC', 'GMT', 'ETC/GMT', 'UCT', 'ETC/UCT', 'ETC/UNIVERSAL', 'UNIVERSAL', 'ETC/ZULU', 'ZULU', 'ETC/GMT0', 'GMT0', 'ETC/GMT+0', 'ETC/GMT-0', 'GMT+0', 'GMT-0', 'ETC/GREENWICH', 'GREENWICH'];
	const dateComponents = [
		['weekday', ['narrow', 'short', 'long']],
		['era', ['narrow', 'short', 'long']],
		['year', ['2-digit', 'numeric']],
		['month', ['2-digit', 'numeric', 'narrow', 'short', 'long']],
		['day', ['2-digit', 'numeric']],
		['dayPeriod', ['narrow', 'short', 'long']],
		['hour', ['2-digit', 'numeric']],
		['minute', ['2-digit', 'numeric']],
		['second', ['2-digit', 'numeric']],
		['fractionalSecondDigits', null],
		['timeZoneName', ['short', 'long', 'shortOffset', 'longOffset', 'shortGeneric', 'longGeneric']],
	];

	const inRange = (value, from, to) => value >= from && value <= to;
	const slavicCardinal = (o) => {
		if (o.v !== 0) return 'other';
		if (o.i10 === 1 && o.i100 !== 11) return 'one';
		if (inRange(o.i10, 2, 4) && !inRange(o.i100, 12, 14)) return 'few';
		return 'many';
	};
	const oneOther = (o) => (o.i === 1 && o.v === 0 ? 'one' : 'other');
	const millions = (o) => o.i !== 0 && o.i1e6 === 0 && o.v === 0;
	const pluralRules = {
		en: {
			cardinal: oneOther,
			ordinal: (o) => {
				if (o.n10 === 1 && o.n100 !== 11) return 'one';
				if (o.n10 === 2 && o.n100 !== 12) return 'two';
				if (o.n10 === 3 && o.n100 !== 13) return 'few';
				return 'other';
			},
			categories: [['one', 'other'], ['one', 'two', 'few', 'other']],
		},
		de: { cardinal: oneOther, categories: [['one', 'other'], ['other']] },
		nl: { cardinal: oneOther, categories: [['one', 'other'], ['other']] },
		sv: {
			cardinal: oneOther,
			ordinal: (o) => ((o.n10 === 1 || o.n10 === 2) && o.n100 !== 11 && o.n100 !== 12 ? 'one' : 'other'),
			categories: [['one', 'other'], ['one', 'other']],
		},
		it: {
			cardinal: (o) => (o.i === 1 && o.v === 0 ? 'one' : millions(o) ? 'many' : 'other'),
			ordinal: (o) => ([11, 8, 80, 800].includes(o.n) ? 'many' : 'other'),
			categories: [['one', 'many', 'other'], ['many', 'other']],
		},
		es: {
			cardinal: (o) => (o.n === 1 ? 'one' : millions(o) ? 'many' : 'other'),
			categories: [['one', 'many', 'other'], ['other']],
		},
		pt: {
			cardinal: (o, region) => {
				if (region === 'PT' ? (o.i === 1 && o.v === 0) : (o.i === 0 || o.i === 1)) return 'one';
				return millions(o) ? 'many' : 'other';
			},
			categories: [['one', 'many', 'other'], ['other']],
		},
		fr: {
			cardinal: (o) => (o.i === 0 || o.i === 1 ? 'one' : millions(o) ? 'many' : 'other'),
			ordinal: (o) => (o.n === 1 ? 'one' : 'other'),
			categories: [['one', 'many', 'other'], ['one', 'other']],
		},
		ru: { cardinal: slavicCardinal, categories: [['one', 'few', 'many', 'other'], ['other']] },
		uk: {
			cardinal: slavicCardinal,
			ordinal: (o) => (o.n10 === 3 && o.n100 !== 13 ? 'few' : 'other'),
			categories: [['one', 'few', 'many', 'other'], ['few', 'other']],
		},
		be: {
			cardinal: (o) => {
				if (o.n10 === 1 && o.n100 !== 11) return 'one';
				if (inRange(o.n10, 2, 4) && !inRange(o.n100, 12, 14)) return 'few';
				if (o.n10 === 0 || inRange(o.n10, 5, 9) || inRange(o.n100, 11, 14)) return 'many';
				return 'other';
			},
			ordinal: (o) => ((o.n10 === 2 || o.n10 === 3) && o.n100 !== 12 && o.n100 !== 13 ? 'few' : 'other'),
			categories: [['one', 'few', 'many', 'other'], ['few', 'other']],
		},
		pl: {
			cardinal: (o) => {
				if (o.i === 1 && o.v === 0) return 'one';
				if (o.v !== 0) return 'other';
				if (inRange(o.i10, 2, 4) && !inRange(o.i100, 12, 14)) return 'few';
				return 'many';
			},
			categories: [['one', 'few', 'many', 'other'], ['other']],
		},
		cs: {
			cardinal: (o) => {
				if (o.v !== 0) return 'many';
				if (o.i === 1) return 'one';
				if (inRange(o.i, 2, 4)) return 'few';
				return 'other';
			},
			categories: [['one', 'few', 'many', 'other'], ['other']],
		},
		tr: { cardinal: (o) => (o.n === 1 ? 'one' : 'other'), categories: [['one', 'other'], ['other']] },
		ar: {
			cardinal: (o) => {
				if (o.n === 0) return 'zero';
				if (o.n === 1) return 'one';
				if (o.n === 2) return 'two';
				if (inRange(o.n100, 3, 10)) return 'few';
				if (inRange(o.n100, 11, 99)) return 'many';
				return 'other';
			},
			categories: [['zero', 'one', 'two', 'few', 'many', 'other'], ['other']],
		},
		fa: { cardinal: (o) => (o.i === 0 || o.n === 1 ? 'one' : 'other'), categories: [['one', 'other'], ['other']] },
		ja: { cardinal: () => 'other', categories: [['other'], ['other']] },
		zh: { cardinal: () => 'other', categories: [['other'], ['other']] },
		ko: { cardinal: () => 'other', categories: [['other'], ['other']] },
		id: { cardinal: () => 'other', categories: [['other'], ['other']] },
	};

	const install = (natives) => {
		const numberSlots = new WeakMap();
		const dateSlots = new WeakMap();
		const pluralSlots = new WeakMap();
		const relativeSlots = new WeakMap();
		const collatorSlots = new WeakMap();
		const listSlots = new WeakMap();
		const localeSlots = new WeakMap();
		const dataCache = new Map();
		const currencyCache = new Map();
		let defaults = null;

		const define = (target, name, value) => Object.defineProperty(target, name, { value, writable: true, configurable: true });
		const brand = (slots, object, method) => {
			const slot = (typeof object === 'object' || typeof object === 'function') && object !== null
				? slots.get(object)
				: undefined;
			if (!slot) {
				throw new TypeError(`Method ${method} called on incompatible receiver`);
			}
			return slot;
		};
		const defaultsOf = () => (defaults ??= natives.intlDefaults());
		const localeData = (base) => {
			if (!dataCache.has(base)) {
				dataCache.set(base, natives.intlLocale(base) ?? null);
			}
			return dataCache.get(base);
		};

		const parseTag = (text) => {
			if (!tagPattern.test(text)) {
				throw new RangeError(`Incorrect locale information provided`);
			}
			const parts = text.toLowerCase().split('-');
			const result = {
				language: languageAliases[parts[0]] ?? parts[0],
				script: '',
				region: '',
				variants: [],
				attributes: [],
				keywords: new Map(),
				others: [],
				privateUse: '',
			};
			let index = 1;
			if (/^[a-z]{4}$/.test(parts[index] ?? '')) {
				result.script = parts[index][0].toUpperCase() + parts[index].slice(1);
				++index;
			}
			if (/^(?:[a-z]{2}|\d{3})$/.test(parts[index] ?? '')) {
				result.region = parts[index].toUpperCase();
				++index;
			}
			while (index < parts.length && /^(?:[a-z\d]{5,8}|\d[a-z\d]{3})$/.test(parts[index])) {
				if (result.variants.includes(parts[index])) {
					throw new RangeError(`Incorrect locale information provided`);
				}
				result.variants.push(parts[index++]);
			}
			const singletons = new Set();
			while (index < parts.length) {
				const singleton = parts[index++];
				if (singleton === 'x') {
					result.privateUse = ['x', ...parts.slice(index)].join('-');
					break;
				}
				if (singletons.has(singleton)) {
					throw new RangeError(`Incorrect locale information provided`);
				}
				singletons.add(singleton);
				const body = [];
				while (index < parts.length && parts[index].length > 1) {
					body.push(parts[index++]);
				}
				if (singleton !== 'u') {
					result.others.push([singleton, ...body].join('-'));
					continue;
				}
				let i = 0;
				while (i < body.length && body[i].length > 2) {
					result.attributes.push(body[i++]);
				}
				while (i < body.length) {
					const key = body[i++];
					const types = [];
					while (i < body.length && body[i].length > 2) {
						types.push(body[i++]);
					}
					if (!result.keywords.has(key)) {
						result.keywords.set(key, types.join('-') || 'true');
					}
				}
			}
			return result;
		};
		const baseOf = (parsed) => [
			parsed.language,
			parsed.script,
			parsed.region,
			...[...parsed.variants].sort(),
		].filter(Boolean).join('-');
		const tagString = (parsed) => {
			const extensions = [...parsed.others];
			if (parsed.attributes.length || parsed.keywords.size) {
				const unicode = ['u', ...parsed.attributes];
				for (const key of [...parsed.keywords.keys()].sort()) {
					const value = parsed.keywords.get(key);
					unicode.push(key);
					if (value && value !== 'true') {
						unicode.push(value);
					}
				}
				extensions.push(unicode.join('-'));
			}
			extensions.sort();
			return [baseOf(parsed), ...extensions, parsed.privateUse].filter(Boolean).join('-');
		};
		const canonicalizeList = (locales) => {
			if (locales === undefined) {
				return [];
			}
			const list = (typeof locales === 'string' || localeSlots.has(locales))
				? [locales]
				: Object(locales);
			const length = Math.min(Math.max(Math.trunc(Number(list.length)) || 0, 0), 2 ** 32);
			const result = [];
			for (let k = 0; k < length; ++k) {
				if (!(k in list)) {
					continue;
				}
				const value = list[k];
				if (typeof value !== 'string' && (typeof value !== 'object' || value === null)) {
					throw new TypeError('Language ID should be string or object.');
				}
				const tag = localeSlots.has(value)
					? localeSlots.get(value).tag
					: tagString(parseTag(String(value)));
				if (!result.includes(tag)) {
					result.push(tag);
				}
			}
			return result;
		};
		const resolveLocale = (locales, keys = []) => {
			let parsed = null;
			let data = null;
			for (const tag of canonicalizeList(locales)) {
				const candidate = parseTag(tag);
				const found = localeData(baseOf(candidate));
				if (found) {
					parsed = candidate;
					data = found;
					break;
				}
			}
			if (!data) {
				try {
					parsed = parseTag(defaultsOf().locale);
				} catch {
					parsed = parseTag('en-US');
				}
				data = localeData(baseOf(parsed)) ?? localeData('en-US');
			}
			const extension = new Map();
			for (const key of keys) {
				if (parsed.keywords.has(key)) {
					extension.set(key, parsed.keywords.get(key));
				}
			}
			return {
				base: baseOf(parsed),
				language: parsed.language,
				region: parsed.region || data.region,
				data,
				extension,
			};
		};
		const localeString = (resolved, used) => {
			const keys = Object.keys(used)
				.filter((key) => used[key] !== undefined && resolved.extension.get(key) === used[key])
				.sort();
			if (!keys.length) {
				return resolved.base;
			}
			return `${resolved.base}-u-${keys.map((key) => (used[key] === 'true' ? key : `${key}-${used[key]}`)).join('-')}`;
		};
		const supportedLocales = (locales, options) => {
			const requested = canonicalizeList(locales);
			if (options !== undefined) {
				getOption(toObject(options), 'localeMatcher', matchers, 'best fit');
			}
			return requested.filter((tag) => localeData(baseOf(parseTag(tag))) !== null);
		};

		const toObject = (options) => {
			if (options === undefined) {
				return Object.create(null);
			} else if (options === null) {
				throw new TypeError('Cannot convert undefined or null to object');
			}
			return Object(options);
		};
		const optionsObject = (options) => {
			if (options === undefined) {
				return Object.create(null);
			} else if (typeof options !== 'object' || options === null) {
				throw new TypeError('Options must be an object');
			}
			return options;
		};
		const getOption = (options, name, values, fallback, type = 'string') => {
			const raw = options[name];
			if (raw === undefined) {
				return fallback;
			} else if (type === 'boolean') {
				return Boolean(raw);
			}
			const value = String(raw);
			if (values && !values.includes(value)) {
				throw new RangeError(`Value ${value} out of range for Intl options property ${name}`);
			}
			return value;
		};
		const defaultNumber = (raw, min, max, fallback, name) => {
			if (raw === undefined) {
				return fallback;
			}
			const value = Number(raw);
			if (Number.isNaN(value) || value < min || value > max) {
				throw new RangeError(`${name} value is out of range.`);
			}
			return Math.floor(value);
		};
		const getNumber = (options, name, min, max, fallback) => defaultNumber(options[name], min, max, fallback, name);
		const getType = (options, name) => {
			const value = getOption(options, name);
			if (value !== undefined && !typePattern.test(value)) {
				throw new RangeError(`Invalid ${name} : ${value}`);
			}
			return value;
		};
		const numberingOf = (resolved, requested) => {
			const native = Object.keys(numberingZeros).find((key) => numberingZeros[key] === resolved.data.zero) ?? 'latn';
			const wanted = requested ?? resolved.extension.get('nu');
			return (wanted !== undefined && numberingZeros[wanted] !== undefined) ? wanted : native;
		};
		const transliterate = (text, zero) => {
			if (zero === '0') {
				return text;
			}
			const base = zero.codePointAt(0);
			return text.replace(/\d/g, (digit) => String.fromCodePoint(base + digit.charCodeAt(0) - 48));
		};
		const pad2 = (value) => String(value).padStart(2, '0');
		const join = (parts) => parts.map((part) => part.value).join('');
		const mergeLiterals = (parts) => {
			const result = [];
			for (const part of parts) {
				if (part.value === '') {
					continue;
				}
				const last = result[result.length - 1];
				if (part.type === 'literal' && last?.type === 'literal' && last.source === part.source) {
					last.value += part.value;
				} else {
					result.push({ ...part });
				}
			}
			return result;
		};
		const fill = (template, parts) => {
			const result = [];
			const pieces = template.split('{0}');
			pieces.forEach((piece, index) => {
				if (index) {
					result.push(...parts);
				}
				if (piece) {
					result.push({ type: 'literal', value: piece });
				}
			});
			return result;
		};

		const normalize = (digits, exp) => {
			const trimmed = digits.replace(/^0+/, '');
			if (!trimmed) {
				return { digits: '0', exp: 0 };
			}
			const stripped = trimmed.replace(/0+$/, '');
			return { digits: stripped, exp: exp + trimmed.length - stripped.length };
		};
		const isZero = (decimal) => decimal.digits === '0';
		const magnitude = (decimal) => (isZero(decimal) ? 0 : decimal.digits.length + decimal.exp - 1);
		const scale = (decimal, power) => (isZero(decimal) ? decimal : { digits: decimal.digits, exp: decimal.exp + power });
		const multiply = (decimal, factor, shift) => normalize(String(BigInt(decimal.digits) * BigInt(factor)), decimal.exp + shift);
		const decimalOfNumber = (value) => {
			if (value === 0) {
				return { digits: '0', exp: 0 };
			}
			const match = /^(\d+)(?:\.(\d+))?(?:e([+-]\d+))?$/.exec(String(value));
			const fraction = match[2] ?? '';
			return normalize(match[1] + fraction, Number(match[3] ?? 0) - fraction.length);
		};
		const increment = (text) => {
			const chars = text.split('');
			let index = chars.length - 1;
			while (index >= 0 && chars[index] === '9') {
				chars[index--] = '0';
			}
			if (index < 0) {
				return `1${chars.join('')}`;
			}
			chars[index] = String(Number(chars[index]) + 1);
			return chars.join('');
		};
		const roundAt = (decimal, unit, mode, negative) => {
			if (isZero(decimal) || decimal.exp >= unit) {
				return decimal;
			}
			const cut = unit - decimal.exp;
			const { digits } = decimal;
			const kept = (cut >= digits.length) ? '' : digits.slice(0, digits.length - cut);
			const rest = (cut >= digits.length) ? '0'.repeat(cut - digits.length) + digits : digits.slice(digits.length - cut);
			const first = rest[0];
			const tail = /[1-9]/.test(rest.slice(1));
			const compare = (first > '5' || (first === '5' && tail)) ? 1 : (first === '5') ? 0 : -1;
			const odd = kept.length > 0 && Number(kept[kept.length - 1]) % 2 === 1;
			let up = false;
			switch (mode) {
			case 'ceil': up = !negative; break;
			case 'floor': up = negative; break;
			case 'expand': up = true; break;
			case 'trunc': up = false; break;
			case 'halfCeil': up = compare > 0 || (compare === 0 && !negative); break;
			case 'halfFloor': up = compare > 0 || (compare === 0 && negative); break;
			case 'halfTrunc': up = compare > 0; break;
			case 'halfEven': up = compare > 0 || (compare === 0 && odd); break;
			default: up = compare >= 0; break;
			}
			return normalize(up ? increment(kept || '0') : (kept || '0'), unit);
		};
		const roundIncrement = (decimal, unit, step, mode, negative) => {
			let power = 0;
			let factor = step;
			while (factor % 10 === 0) {
				factor /= 10;
				++power;
			}
			if (factor === 1) {
				return roundAt(decimal, unit + power, mode, negative);
			}
			const inverse = { 2: [5, -1], 5: [2, -1], 25: [4, -2] }[factor];
			const scaled = multiply(decimal, inverse[0], inverse[1]);
			const rounded = roundAt(scaled, unit + power, mode, negative);
			return multiply(rounded, factor, 0);
		};
		const splitDecimal = (decimal) => {
			if (isZero(decimal)) {
				return ['0', ''];
			}
			const point = decimal.digits.length + decimal.exp;
			if (point <= 0) {
				return ['0', '0'.repeat(-point) + decimal.digits];
			} else if (point >= decimal.digits.length) {
				return [decimal.digits + '0'.repeat(point - decimal.digits.length), ''];
			}
			return [decimal.digits.slice(0, point), decimal.digits.slice(point)];
		};
		const roundNumber = (decimal, settings, negative) => {
			const significant = () => {
				const unit = magnitude(decimal) - settings.maxSD + 1;
				return { value: roundAt(decimal, unit, settings.mode, negative), unit, kind: 'significant' };
			};
			const fraction = () => {
				const unit = -settings.maxFD;
				const value = settings.increment === 1
					? roundAt(decimal, unit, settings.mode, negative)
					: roundIncrement(decimal, unit, settings.increment, settings.mode, negative);
				return { value, unit, kind: 'fraction' };
			};
			let chosen;
			if (settings.type === 'significant') {
				chosen = significant();
			} else if (settings.type === 'fraction') {
				chosen = fraction();
			} else {
				const bySignificant = significant();
				const byFraction = fraction();
				const sigFirst = bySignificant.unit <= byFraction.unit;
				chosen = (settings.type === 'lessPrecision')
					? (sigFirst ? byFraction : bySignificant)
					: (sigFirst ? bySignificant : byFraction);
			}
			let [integer, fractionDigits] = splitDecimal(chosen.value);
			if (chosen.kind === 'significant') {
				if (integer !== '0') {
					fractionDigits = fractionDigits.padEnd(Math.max(0, settings.minSD - integer.length), '0');
				} else if (isZero(chosen.value)) {
					fractionDigits = '0'.repeat(Math.max(0, settings.minSD - 1));
				} else {
					const leading = /^0*/.exec(fractionDigits)[0].length;
					fractionDigits = fractionDigits.padEnd(leading + settings.minSD, '0');
				}
			} else {
				fractionDigits = fractionDigits.padEnd(settings.minFD, '0');
			}
			if (settings.trailing === 'stripIfInteger' && /^0*$/.test(fractionDigits)) {
				fractionDigits = '';
			}
			integer = integer.padStart(settings.minID, '0');
			return { integer, fraction: fractionDigits, value: chosen.value };
		};
		const toMathValue = (input) => {
			let value = input;
			if (typeof value === 'bigint') {
				const negative = value < 0n;
				return { kind: 'finite', negative, decimal: normalize(String(negative ? -value : value), 0) };
			}
			if (typeof value === 'string') {
				const text = value.trim();
				const match = /^([+-])?(?:(\d+)(?:\.(\d*))?|\.(\d+))(?:e([+-]?\d+))?$/i.exec(text);
				if (match) {
					const fraction = match[3] ?? match[4] ?? '';
					return {
						kind: 'finite',
						negative: match[1] === '-',
						decimal: normalize((match[2] ?? '') + fraction, Number(match[5] ?? 0) - fraction.length),
					};
				}
				value = Number(text);
			} else {
				value = Number(value);
			}
			if (Number.isNaN(value)) {
				return { kind: 'nan', negative: false };
			} else if (!Number.isFinite(value)) {
				return { kind: 'infinity', negative: value < 0 };
			}
			return {
				kind: 'finite',
				negative: value < 0 || Object.is(value, -0),
				decimal: decimalOfNumber(Math.abs(value)),
			};
		};

		const digitOptions = (options, minDefault, maxDefault, notation) => {
			const minID = getNumber(options, 'minimumIntegerDigits', 1, 21, 1);
			const minFD = options.minimumFractionDigits;
			const maxFD = options.maximumFractionDigits;
			const minSD = options.minimumSignificantDigits;
			const maxSD = options.maximumSignificantDigits;
			const step = getNumber(options, 'roundingIncrement', 1, 5000, 1);
			if (!roundingIncrements.includes(step)) {
				throw new RangeError('roundingIncrement value is out of range.');
			}
			const mode = getOption(options, 'roundingMode', roundingModes, 'halfExpand');
			const priority = getOption(options, 'roundingPriority', ['auto', 'morePrecision', 'lessPrecision'], 'auto');
			const trailing = getOption(options, 'trailingZeroDisplay', ['auto', 'stripIfInteger'], 'auto');
			const maxFallback = (step !== 1) ? minDefault : maxDefault;
			const hasSd = minSD !== undefined || maxSD !== undefined;
			const hasFd = minFD !== undefined || maxFD !== undefined;
			let needSd = true;
			let needFd = true;
			if (priority === 'auto') {
				needSd = hasSd;
				if (needSd || (!hasFd && notation === 'compact')) {
					needFd = false;
				}
			}
			const settings = {
				minID,
				increment: step,
				mode,
				priority,
				trailing,
				type: 'fraction',
				minFD: 0,
				maxFD: 3,
				minSD: 1,
				maxSD: 21,
				showFd: needFd,
				showSd: needSd,
			};
			if (needSd && hasSd) {
				settings.minSD = defaultNumber(minSD, 1, 21, 1, 'minimumSignificantDigits');
				settings.maxSD = defaultNumber(maxSD, settings.minSD, 21, 21, 'maximumSignificantDigits');
			}
			if (needFd) {
				if (hasFd) {
					let min = defaultNumber(minFD, 0, 100, undefined, 'minimumFractionDigits');
					let max = defaultNumber(maxFD, 0, 100, undefined, 'maximumFractionDigits');
					if (min === undefined) {
						min = Math.min(minDefault, max);
					} else if (max === undefined) {
						max = Math.max(maxFallback, min);
					} else if (min > max) {
						throw new RangeError('maximumFractionDigits value is out of range.');
					}
					settings.minFD = min;
					settings.maxFD = max;
				} else {
					settings.minFD = minDefault;
					settings.maxFD = maxFallback;
				}
			}
			if (!needSd && !needFd) {
				Object.assign(settings, { type: 'morePrecision', minFD: 0, maxFD: 0, minSD: 1, maxSD: 2, showFd: true, showSd: true, priority: 'morePrecision' });
			} else if (priority === 'auto') {
				settings.type = hasSd ? 'significant' : 'fraction';
			} else {
				settings.type = priority;
			}
			if (step !== 1) {
				if (settings.type !== 'fraction') {
					throw new TypeError('roundingIncrement can only be used with fraction digits rounding');
				} else if (settings.maxFD !== settings.minFD) {
					throw new RangeError('maximumFractionDigits must equal minimumFractionDigits with roundingIncrement');
				}
			}
			return settings;
		};
		const digitResolved = (settings, target) => {
			target.minimumIntegerDigits = settings.minID;
			if (settings.showFd) {
				target.minimumFractionDigits = settings.minFD;
				target.maximumFractionDigits = settings.maxFD;
			}
			if (settings.showSd) {
				target.minimumSignificantDigits = settings.minSD;
				target.maximumSignificantDigits = settings.maxSD;
			}
			return target;
		};

		const pluralOperands = (text) => {
			const [integer, fraction = ''] = text.split('.');
			const trimmed = fraction.replace(/0+$/, '');
			return {
				n: Number(text),
				i: Number(integer),
				v: fraction.length,
				f: fraction ? Number(fraction) : 0,
				t: trimmed ? Number(trimmed) : 0,
				i10: Number(integer.slice(-1)),
				i100: Number(integer.slice(-2)),
				i1e6: Number(integer.slice(-6)),
				n10: trimmed ? NaN : Number(integer.slice(-1)),
				n100: trimmed ? NaN : Number(integer.slice(-2)),
			};
		};
		const pluralCategory = (language, region, text, ordinal) => {
			const rules = pluralRules[language] ?? pluralRules.en;
			const rule = ordinal ? rules.ordinal : rules.cardinal;
			return rule ? rule(pluralOperands(text), region) : 'other';
		};
		const pluralForm = (forms, language, region, text) => {
			if (typeof forms === 'string') {
				return forms;
			}
			return forms[pluralCategory(language, region, text, false)] ?? forms.other;
		};

		const groupDigits = (integer, format) => {
			const { primaryGroup, secondaryGroup } = format.data;
			const minimum = (format.useGrouping === 'always')
				? 1
				: (format.useGrouping === 'min2')
				? 2
				: (minimumGrouping2.has(format.language) || (format.language === 'pt' && format.region === 'PT'))
				? 2
				: 1;
			if (format.useGrouping === false || !format.data.group || integer.length < primaryGroup + minimum) {
				return [integer];
			}
			const groups = [integer.slice(-primaryGroup)];
			let rest = integer.slice(0, -primaryGroup);
			while (rest.length > secondaryGroup) {
				groups.unshift(rest.slice(-secondaryGroup));
				rest = rest.slice(0, -secondaryGroup);
			}
			if (rest) {
				groups.unshift(rest);
			}
			return groups;
		};
		const compactPattern = (format, exponent) => {
			const table = compactData[format.language] ?? compactData.en;
			const list = (format.compactDisplay === 'long' ? table.long : null) ?? table.short;
			let found = null;
			for (const [power, forms] of list) {
				if (power <= exponent) {
					found = { power, forms };
				}
			}
			return found;
		};
		const numberBody = (format, math) => {
			if (math.kind === 'nan') {
				return { parts: [{ type: 'nan', value: nanNames[format.language] ?? 'NaN' }], negative: false, zero: false, nan: true, text: '0' };
			} else if (math.kind === 'infinity') {
				return { parts: [{ type: 'infinity', value: '∞' }], negative: math.negative, zero: false, text: '0' };
			}
			let decimal = math.decimal;
			if (format.style === 'percent') {
				decimal = scale(decimal, 2);
			}
			let exponent = 0;
			let compact = null;
			let rounded;
			if (format.notation === 'scientific' || format.notation === 'engineering') {
				const pick = (power) => (format.notation === 'engineering' ? Math.floor(power / 3) * 3 : power);
				exponent = pick(magnitude(decimal));
				rounded = roundNumber(scale(decimal, -exponent), format.digits, math.negative);
				const grown = isZero(rounded.value) ? exponent : pick(magnitude(rounded.value) + exponent);
				if (grown !== exponent) {
					exponent = grown;
					rounded = roundNumber(scale(decimal, -exponent), format.digits, math.negative);
				}
			} else if (format.notation === 'compact') {
				const power = magnitude(decimal);
				compact = compactPattern(format, power);
				exponent = compact ? compact.power : 0;
				rounded = roundNumber(scale(decimal, -exponent), format.digits, math.negative);
				const grown = isZero(rounded.value) ? power : magnitude(rounded.value) + exponent;
				if (grown > power) {
					const next = compactPattern(format, grown);
					if ((next?.power ?? 0) !== exponent) {
						compact = next;
						exponent = next ? next.power : 0;
						rounded = roundNumber(scale(decimal, -exponent), format.digits, math.negative);
					}
				}
			} else {
				rounded = roundNumber(decimal, format.digits, math.negative);
			}
			const parts = [];
			groupDigits(rounded.integer, format).forEach((group, index) => {
				if (index) {
					parts.push({ type: 'group', value: format.data.group });
				}
				parts.push({ type: 'integer', value: transliterate(group, format.zero) });
			});
			if (rounded.fraction) {
				parts.push({ type: 'decimal', value: format.data.decimal });
				parts.push({ type: 'fraction', value: transliterate(rounded.fraction, format.zero) });
			}
			if (format.notation === 'scientific' || format.notation === 'engineering') {
				parts.push({ type: 'exponentSeparator', value: 'E' });
				if (exponent < 0) {
					parts.push({ type: 'exponentMinusSign', value: format.data.minus });
				}
				parts.push({ type: 'exponentInteger', value: transliterate(String(Math.abs(exponent)), format.zero) });
			}
			const text = rounded.integer + (rounded.fraction ? `.${rounded.fraction}` : '');
			const body = { parts, negative: math.negative, zero: isZero(rounded.value), text };
			if (compact) {
				const template = pluralForm(compact.forms, format.language, format.region, text);
				body.parts = [];
				for (const piece of fill(template, [{ type: 'number' }])) {
					if (piece.type === 'number') {
						body.parts.push(...parts);
					} else {
						for (const chunk of piece.value.split(/(\s+)/)) {
							if (chunk) {
								body.parts.push({ type: /^\s+$/.test(chunk) ? 'literal' : 'compact', value: chunk });
							}
						}
					}
				}
			}
			return body;
		};
		const currencyInfo = (format) => {
			const key = `${format.base}|${format.currency}`;
			if (!currencyCache.has(key)) {
				currencyCache.set(key, natives.intlCurrency(format.base, format.currency));
			}
			return currencyCache.get(key);
		};
		const currencyText = (format) => {
			const code = format.currency;
			const info = currencyInfo(format);
			switch (format.currencyDisplay) {
			case 'code': return code;
			case 'name': return info.name || code;
			case 'narrowSymbol': return (info.own && info.symbol) || narrowCurrencySymbols[code] || info.any || info.symbol || currencySymbols[code] || code;
			default: return (info.own && info.symbol) || currencySymbols[code] || info.symbol || code;
			}
		};
		const affixParts = (affix, markers) => {
			const result = [];
			for (const char of affix) {
				const marker = markers[char];
				if (marker) {
					result.push({ ...marker });
				} else {
					result.push({ type: 'literal', value: char });
				}
			}
			return mergeLiterals(result);
		};
		const unitTemplate = (format, text) => {
			const { unit } = format;
			const plural = pluralCategory('en', '', text, false) === 'one' ? 0 : 1;
			const symbolOf = (name, index) => {
				const local = (format.language === 'ru')
					? unitRussian[name]
					: (format.language === 'en')
					? undefined
					: unitUniversal[name];
				const value = local ?? unitSymbols[name] ?? name;
				return Array.isArray(value) ? value[index] : value;
			};
			const longOf = (name, index) => {
				const value = unitLong[name] ?? [name, `${name}s`];
				return value[index];
			};
			const [numerator, denominator] = unit.split('-per-');
			if (format.unitDisplay === 'long' && format.language === 'en') {
				return denominator
					? `{0} ${longOf(numerator, plural)} per ${longOf(denominator, 0)}`
					: `{0} ${longOf(numerator, plural)}`;
			} else if (format.unitDisplay === 'long' && format.language === 'ru' && !denominator && unitRussianLong[numerator]) {
				return `{0} ${pluralForm(unitRussianLong[numerator], 'ru', '', text)}`;
			}
			const per = (name) => ((format.language === 'ru') ? unitRussian[name] : undefined) ?? unitPer[name] ?? symbolOf(name, 0);
			const symbol = denominator
				? `${symbolOf(numerator, plural)}/${per(denominator)}`
				: symbolOf(numerator, plural);
			if (format.unitDisplay === 'narrow') {
				const narrow = denominator ? symbol : (format.language === 'en' ? (unitNarrow[numerator] ?? symbol) : symbol);
				return /\s/.test(narrow) ? `{0} ${narrow}` : `{0}${narrow}`;
			}
			return (format.language === 'en' && (symbol === '%' || symbol.startsWith('°'))) ? `{0}${symbol}` : `{0} ${symbol}`;
		};
		const formatNumberParts = (format, input) => {
			const math = toMathValue(input);
			const body = numberBody(format, math);
			let sign = null;
			switch (format.signDisplay) {
			case 'auto': sign = body.negative ? 'minus' : null; break;
			case 'always': sign = body.negative ? 'minus' : 'plus'; break;
			case 'exceptZero': sign = (body.zero || body.nan) ? null : body.negative ? 'minus' : 'plus'; break;
			case 'negative': sign = (body.negative && !body.zero) ? 'minus' : null; break;
			default: sign = null; break;
			}
			const signParts = sign === 'minus'
				? [{ type: 'minusSign', value: format.data.minus }]
				: sign === 'plus'
				? [{ type: 'plusSign', value: format.data.plus }]
				: [];
			if (format.style === 'percent') {
				const percent = { type: 'percentSign', value: format.data.percent };
				if (format.language === 'tr') {
					return mergeLiterals([...signParts, percent, ...body.parts]);
				}
				const space = format.language === 'fr' ? narrowNbsp : percentSpaced.has(format.language) ? nbsp : '';
				return mergeLiterals([...signParts, ...body.parts, { type: 'literal', value: space }, percent]);
			}
			if (format.style === 'currency') {
				const currency = { type: 'currency', value: currencyText(format) };
				if (format.currencyDisplay === 'name') {
					return mergeLiterals([...signParts, ...body.parts, { type: 'literal', value: ' ' }, currency]);
				}
				const accounting = format.currencySign === 'accounting' && sign === 'minus' && format.data.accountingPattern[0].includes('(');
				let [prefix, suffix] = accounting ? format.data.accountingPattern : format.data.currencyPattern;
				const digitsNext = body.parts[0]?.type === 'integer';
				if (digitsNext && /\p{L}$/u.test(currency.value) && prefix.endsWith('¤')) {
					prefix += nbsp;
				}
				if (digitsNext && /^\p{L}/u.test(currency.value) && suffix.startsWith('¤')) {
					suffix = nbsp + suffix;
				}
				const markers = { '¤': currency, '(': { type: 'literal', value: '(' }, [format.data.minus]: { type: 'minusSign', value: format.data.minus } };
				return mergeLiterals([
					...(accounting ? [] : signParts),
					...affixParts(prefix, markers),
					...body.parts,
					...affixParts(suffix, markers),
				]);
			}
			if (format.style === 'unit') {
				const template = unitTemplate(format, body.text);
				const parts = [];
				for (const piece of fill(template, [{ type: 'number' }])) {
					if (piece.type === 'number') {
						parts.push(...signParts, ...body.parts);
					} else {
						for (const chunk of piece.value.split(/(\s+)/)) {
							if (chunk) {
								parts.push({ type: /^\s+$/.test(chunk) ? 'literal' : 'unit', value: chunk });
							}
						}
					}
				}
				return mergeLiterals(parts);
			}
			return mergeLiterals([...signParts, ...body.parts]);
		};
		const groupingOption = (options, fallback) => {
			const raw = options.useGrouping;
			if (raw === undefined) {
				return fallback;
			} else if (raw === true) {
				return 'always';
			} else if (!raw) {
				return false;
			}
			const value = String(raw);
			if (value === 'true' || value === 'false') {
				return fallback;
			} else if (!['min2', 'auto', 'always'].includes(value)) {
				throw new RangeError(`Value ${value} out of range for Intl.NumberFormat options property useGrouping`);
			}
			return value;
		};
		const validUnit = (unit) => {
			const [numerator, denominator, extra] = unit.split('-per-');
			return extra === undefined
				&& sanctionedUnits.includes(numerator)
				&& (denominator === undefined || sanctionedUnits.includes(denominator));
		};
		const createNumberFormat = (locales, options) => {
			const o = toObject(options);
			getOption(o, 'localeMatcher', matchers, 'best fit');
			const requestedNumbering = getType(o, 'numberingSystem');
			const resolved = resolveLocale(locales, ['nu']);
			const numberingSystem = numberingOf(resolved, requestedNumbering);
			const style = getOption(o, 'style', ['decimal', 'percent', 'currency', 'unit'], 'decimal');
			let currency = getOption(o, 'currency');
			if (currency !== undefined) {
				if (!/^[a-z]{3}$/i.test(currency)) {
					throw new RangeError(`Invalid currency code : ${currency}`);
				}
				currency = currency.toUpperCase();
			}
			const currencyDisplay = getOption(o, 'currencyDisplay', ['code', 'symbol', 'narrowSymbol', 'name'], 'symbol');
			const currencySign = getOption(o, 'currencySign', ['standard', 'accounting'], 'standard');
			const unit = getOption(o, 'unit');
			if (unit !== undefined && !validUnit(unit)) {
				throw new RangeError(`Invalid unit argument for Intl.NumberFormat() '${unit}'`);
			}
			const unitDisplay = getOption(o, 'unitDisplay', ['short', 'narrow', 'long'], 'short');
			if (style === 'currency' && currency === undefined) {
				throw new TypeError('Currency code is required with currency style.');
			} else if (style === 'unit' && unit === undefined) {
				throw new TypeError('Unit is required with unit style.');
			}
			const notation = getOption(o, 'notation', ['standard', 'scientific', 'engineering', 'compact'], 'standard');
			const cents = (style === 'currency') ? (currencyDigits[currency] ?? 2) : 0;
			const minDefault = (style === 'currency' && notation === 'standard') ? cents : 0;
			const maxDefault = (style === 'currency' && notation === 'standard') ? cents : (style === 'percent') ? 0 : 3;
			const digits = digitOptions(o, minDefault, maxDefault, notation);
			const compactDisplay = getOption(o, 'compactDisplay', ['short', 'long'], 'short');
			const useGrouping = groupingOption(o, notation === 'compact' ? 'min2' : 'auto');
			const signDisplay = getOption(o, 'signDisplay', ['auto', 'never', 'always', 'exceptZero', 'negative'], 'auto');
			return {
				locale: localeString(resolved, { nu: numberingSystem }),
				base: resolved.base,
				language: resolved.language,
				region: resolved.region,
				data: resolved.data,
				numberingSystem,
				zero: numberingZeros[numberingSystem],
				style,
				currency: style === 'currency' ? currency : undefined,
				currencyDisplay,
				currencySign,
				unit: style === 'unit' ? unit : undefined,
				unitDisplay,
				notation,
				compactDisplay,
				useGrouping,
				signDisplay,
				digits,
			};
		};
		const numberResolved = (format) => {
			const result = { locale: format.locale, numberingSystem: format.numberingSystem, style: format.style };
			if (format.style === 'currency') {
				Object.assign(result, {
					currency: format.currency,
					currencyDisplay: format.currencyDisplay,
					currencySign: format.currencySign,
				});
			}
			if (format.style === 'unit') {
				Object.assign(result, { unit: format.unit, unitDisplay: format.unitDisplay });
			}
			digitResolved(format.digits, result);
			result.useGrouping = format.useGrouping;
			result.notation = format.notation;
			if (format.notation === 'compact') {
				result.compactDisplay = format.compactDisplay;
			}
			Object.assign(result, {
				signDisplay: format.signDisplay,
				roundingIncrement: format.digits.increment,
				roundingMode: format.digits.mode,
				roundingPriority: format.digits.priority,
				trailingZeroDisplay: format.digits.trailing,
			});
			return result;
		};
		const rangeValue = (value, name) => {
			if (value === undefined) {
				throw new TypeError(`${name} is undefined`);
			}
			const math = toMathValue(value);
			if (math.kind === 'nan') {
				throw new RangeError('Invalid number range');
			}
			return value;
		};
		const numberRangeParts = (format, start, end) => {
			const a = formatNumberParts(format, rangeValue(start, 'start'));
			const b = formatNumberParts(format, rangeValue(end, 'end'));
			if (join(a) === join(b)) {
				return [{ type: 'approximatelySign', value: '~', source: 'shared' }, ...a.map((part) => ({ ...part, source: 'shared' }))];
			}
			return [
				...a.map((part) => ({ ...part, source: 'startRange' })),
				{ type: 'literal', value: '–', source: 'shared' },
				...b.map((part) => ({ ...part, source: 'endRange' })),
			];
		};

		const defineClass = (constructor, name, length, slots, methods, getters = {}) => {
			Object.defineProperty(constructor, 'name', { value: name, configurable: true });
			Object.defineProperty(constructor, 'length', { value: length, configurable: true });
			const prototype = constructor.prototype;
			for (const [key, method] of Object.entries(methods)) {
				define(prototype, key, method);
			}
			for (const [key, getter] of Object.entries(getters)) {
				Object.defineProperty(prototype, key, { get: getter, configurable: true });
			}
			Object.defineProperty(prototype, Symbol.toStringTag, { value: `Intl.${name}`, configurable: true });
			if (slots) {
				define(constructor, 'supportedLocalesOf', function supportedLocalesOf(locales, options) {
					return supportedLocales(locales, options);
				});
			}
			return constructor;
		};
		const boundGetter = (slots, label, make) => function () {
			const slot = brand(slots, this, label);
			slot.bound ??= make(slot);
			return slot.bound;
		};

		function NumberFormat(locales, options) {
			if (!new.target) {
				return new NumberFormat(locales, options);
			}
			numberSlots.set(this, createNumberFormat(locales, options));
		}
		defineClass(NumberFormat, 'NumberFormat', 0, numberSlots, {
			formatToParts(value) {
				return formatNumberParts(brand(numberSlots, this, 'Intl.NumberFormat.prototype.formatToParts'), value);
			},
			formatRange(start, end) {
				return join(numberRangeParts(brand(numberSlots, this, 'Intl.NumberFormat.prototype.formatRange'), start, end));
			},
			formatRangeToParts(start, end) {
				return numberRangeParts(brand(numberSlots, this, 'Intl.NumberFormat.prototype.formatRangeToParts'), start, end);
			},
			resolvedOptions() {
				return numberResolved(brand(numberSlots, this, 'Intl.NumberFormat.prototype.resolvedOptions'));
			},
		}, {
			format: boundGetter(numberSlots, 'get Intl.NumberFormat.prototype.format', (slot) => (value) => join(formatNumberParts(slot, value))),
		});

		function PluralRules(locales, options) {
			if (!new.target) {
				throw new TypeError("Constructor Intl.PluralRules requires 'new'");
			}
			const o = toObject(options);
			getOption(o, 'localeMatcher', matchers, 'best fit');
			const type = getOption(o, 'type', ['cardinal', 'ordinal'], 'cardinal');
			const digits = digitOptions(o, 0, 3, 'standard');
			const resolved = resolveLocale(locales);
			pluralSlots.set(this, { resolved, type, digits });
		}
		const pluralSelect = (slot, value) => {
			const math = toMathValue(Number(value));
			if (math.kind !== 'finite') {
				return 'other';
			}
			const rounded = roundNumber(math.decimal, slot.digits, math.negative);
			const text = rounded.integer + (rounded.fraction ? `.${rounded.fraction}` : '');
			return pluralCategory(slot.resolved.language, slot.resolved.region, text, slot.type === 'ordinal');
		};
		defineClass(PluralRules, 'PluralRules', 0, pluralSlots, {
			select(value) {
				return pluralSelect(brand(pluralSlots, this, 'Intl.PluralRules.prototype.select'), value);
			},
			selectRange(start, end) {
				const slot = brand(pluralSlots, this, 'Intl.PluralRules.prototype.selectRange');
				if (start === undefined || end === undefined) {
					throw new TypeError('start or end is undefined');
				}
				if (Number.isNaN(Number(start)) || Number.isNaN(Number(end))) {
					throw new RangeError('Invalid number range');
				}
				return pluralSelect(slot, end);
			},
			resolvedOptions() {
				const slot = brand(pluralSlots, this, 'Intl.PluralRules.prototype.resolvedOptions');
				const rules = pluralRules[slot.resolved.language] ?? pluralRules.en;
				const result = digitResolved(slot.digits, { locale: slot.resolved.base, type: slot.type });
				Object.assign(result, {
					pluralCategories: [...rules.categories[slot.type === 'ordinal' ? 1 : 0]],
					roundingIncrement: slot.digits.increment,
					roundingMode: slot.digits.mode,
					roundingPriority: slot.digits.priority,
					trailingZeroDisplay: slot.digits.trailing,
				});
				return result;
			},
		});

		function RelativeTimeFormat(locales, options) {
			if (!new.target) {
				throw new TypeError("Constructor Intl.RelativeTimeFormat requires 'new'");
			}
			const o = toObject(options);
			getOption(o, 'localeMatcher', matchers, 'best fit');
			const requestedNumbering = getType(o, 'numberingSystem');
			const resolved = resolveLocale(locales, ['nu']);
			const numberingSystem = numberingOf(resolved, requestedNumbering);
			const style = getOption(o, 'style', ['long', 'short', 'narrow'], 'long');
			const numeric = getOption(o, 'numeric', ['always', 'auto'], 'always');
			const number = createNumberFormat(resolved.base, { numberingSystem });
			relativeSlots.set(this, {
				locale: localeString(resolved, { nu: numberingSystem }),
				resolved,
				numberingSystem,
				style,
				numeric,
				number,
			});
		}
		const relativeParts = (slot, input, rawUnit) => {
			const value = Number(input);
			if (!Number.isFinite(value)) {
				throw new RangeError('Value need to be finite number for Intl.RelativeTimeFormat.prototype.format()');
			}
			const unitText = String(rawUnit);
			const unit = unitText.endsWith('s') ? unitText.slice(0, -1) : unitText;
			if (!relativeUnits.includes(unit)) {
				throw new RangeError(`Invalid unit argument for format() '${unitText}'`);
			}
			const { language, region } = slot.resolved;
			const data = relativeData[language] ?? relativeData.en;
			const english = !relativeData[language];
			if (slot.numeric === 'auto') {
				const phrase = relativeAuto[english ? 'en' : language][unit]?.[Object.is(value, -0) ? 0 : value];
				if (phrase !== undefined) {
					return [{ type: 'literal', value: phrase }];
				}
			}
			const negative = value < 0 || Object.is(value, -0);
			const numberParts = formatNumberParts(slot.number, Math.abs(value)).map((part) => ({ ...part, unit }));
			const rounded = roundNumber(decimalOfNumber(Math.abs(value)), slot.number.digits, false);
			const text = rounded.integer + (rounded.fraction ? `.${rounded.fraction}` : '');
			const narrow = (slot.style === 'narrow') ? data.narrow : null;
			const table = narrow
				? narrow.units
				: (negative && data.pastLong)
				? data.pastLong
				: (slot.style !== 'long' && data.short)
				? data.short
				: data.long;
			const noun = pluralForm(table[unit], english ? 'en' : language, region, text);
			const joiner = (narrow ?? data).joiner ?? ' ';
			const template = negative ? (narrow ?? data).past : (narrow ?? data).future;
			const [before, after = ''] = template.split('{0}');
			return mergeLiterals([
				{ type: 'literal', value: before },
				...numberParts,
				{ type: 'literal', value: joiner + noun + after },
			]);
		};
		defineClass(RelativeTimeFormat, 'RelativeTimeFormat', 0, relativeSlots, {
			format(value, unit) {
				return join(relativeParts(brand(relativeSlots, this, 'Intl.RelativeTimeFormat.prototype.format'), value, unit));
			},
			formatToParts(value, unit) {
				return relativeParts(brand(relativeSlots, this, 'Intl.RelativeTimeFormat.prototype.formatToParts'), value, unit);
			},
			resolvedOptions() {
				const slot = brand(relativeSlots, this, 'Intl.RelativeTimeFormat.prototype.resolvedOptions');
				return { locale: slot.locale, style: slot.style, numeric: slot.numeric, numberingSystem: slot.numberingSystem };
			},
		});

		function ListFormat(locales, options) {
			if (!new.target) {
				throw new TypeError("Constructor Intl.ListFormat requires 'new'");
			}
			const resolved = resolveLocale(locales);
			const o = optionsObject(options);
			getOption(o, 'localeMatcher', matchers, 'best fit');
			const type = getOption(o, 'type', ['conjunction', 'disjunction', 'unit'], 'conjunction');
			const style = getOption(o, 'style', ['long', 'short', 'narrow'], 'long');
			listSlots.set(this, { resolved, type, style });
		}
		const listPatterns = (slot) => {
			const entry = listData[slot.resolved.language] ?? listData.en;
			const group = entry[slot.type];
			return group[slot.style] ?? group.long;
		};
		const spanishWord = (pattern, next) => {
			if (pattern.includes(' y ') && /^h?[iíÍI](?![aeoáéó])/i.test(next)) {
				return pattern.replace(' y ', ' e ');
			} else if (pattern.includes(' o ') && /^(?:h?[oóOÓ]|8|11(?!\d))/i.test(next)) {
				return pattern.replace(' o ', ' u ');
			}
			return pattern;
		};
		const listParts = (slot, input) => {
			const list = [];
			if (input !== undefined) {
				for (const item of input) {
					if (typeof item !== 'string') {
						throw new TypeError(`Iterable yielded ${String(item)} which is not a string`);
					}
					list.push(item);
				}
			}
			const patterns = listPatterns(slot);
			const element = (value) => [{ type: 'element', value }];
			const apply = (pattern, first, rest, next) => {
				const template = slot.resolved.language === 'es' ? spanishWord(pattern, next) : pattern;
				const result = [];
				for (const piece of template.split(/(\{[01]\})/)) {
					if (piece === '{0}') {
						result.push(...first);
					} else if (piece === '{1}') {
						result.push(...rest);
					} else if (piece) {
						result.push({ type: 'literal', value: piece });
					}
				}
				return result;
			};
			const count = list.length;
			if (!count) {
				return [];
			} else if (count === 1) {
				return element(list[0]);
			}
			let parts = apply(count === 2 ? patterns.two : patterns.end, element(list[count - 2]), element(list[count - 1]), list[count - 1]);
			for (let index = count - 3; index >= 1; --index) {
				parts = apply(patterns.middle, element(list[index]), parts, list[index + 1]);
			}
			if (count > 2) {
				parts = apply(patterns.start, element(list[0]), parts, list[1]);
			}
			return mergeLiterals(parts);
		};
		defineClass(ListFormat, 'ListFormat', 0, listSlots, {
			format(list) {
				return join(listParts(brand(listSlots, this, 'Intl.ListFormat.prototype.format'), list));
			},
			formatToParts(list) {
				return listParts(brand(listSlots, this, 'Intl.ListFormat.prototype.formatToParts'), list);
			},
			resolvedOptions() {
				const slot = brand(listSlots, this, 'Intl.ListFormat.prototype.resolvedOptions');
				return { locale: slot.resolved.base, type: slot.type, style: slot.style };
			},
		});

		function Collator(locales, options) {
			if (!new.target) {
				return new Collator(locales, options);
			}
			const o = toObject(options);
			const usage = getOption(o, 'usage', ['sort', 'search'], 'sort');
			getOption(o, 'localeMatcher', matchers, 'best fit');
			getType(o, 'collation');
			let numeric = getOption(o, 'numeric', null, undefined, 'boolean');
			let caseFirst = getOption(o, 'caseFirst', ['upper', 'lower', 'false'], undefined);
			const resolved = resolveLocale(locales, ['kn', 'kf']);
			const used = {};
			if (numeric === undefined && resolved.extension.has('kn')) {
				numeric = resolved.extension.get('kn') !== 'false';
				used.kn = resolved.extension.get('kn');
			}
			if (caseFirst === undefined && ['upper', 'lower', 'false'].includes(resolved.extension.get('kf'))) {
				caseFirst = resolved.extension.get('kf');
				used.kf = caseFirst;
			}
			const sensitivity = getOption(o, 'sensitivity', ['base', 'accent', 'case', 'variant'], 'variant');
			const ignorePunctuation = getOption(o, 'ignorePunctuation', null, false, 'boolean');
			collatorSlots.set(this, {
				locale: localeString(resolved, used),
				base: resolved.base,
				usage,
				sensitivity,
				ignorePunctuation,
				numeric: numeric ?? false,
				caseFirst: caseFirst ?? 'false',
			});
		}
		const stripMarks = (text) => text.normalize('NFD').replace(/\p{Mn}/gu, '');
		const collate = (slot, x, y) => {
			let a = String(x);
			let b = String(y);
			if (a === b) {
				return 0;
			}
			if (slot.sensitivity === 'base' || slot.sensitivity === 'case') {
				a = stripMarks(a);
				b = stripMarks(b);
			}
			const caseless = slot.sensitivity === 'base' || slot.sensitivity === 'accent';
			const flags = (caseless ? 1 : 0) | (slot.ignorePunctuation ? 2 : 0) | (slot.numeric ? 4 : 0);
			return Math.sign(natives.intlCompare(slot.base, a, b, flags));
		};
		defineClass(Collator, 'Collator', 0, collatorSlots, {
			resolvedOptions() {
				const slot = brand(collatorSlots, this, 'Intl.Collator.prototype.resolvedOptions');
				return {
					locale: slot.locale,
					usage: slot.usage,
					sensitivity: slot.sensitivity,
					ignorePunctuation: slot.ignorePunctuation,
					collation: 'default',
					numeric: slot.numeric,
					caseFirst: slot.caseFirst,
				};
			},
		}, {
			compare: boundGetter(collatorSlots, 'get Intl.Collator.prototype.compare', (slot) => (x, y) => collate(slot, x, y)),
		});

		const localeOptions = ['calendar', 'collation', 'hourCycle', 'caseFirst', 'numeric', 'numberingSystem'];
		const localeKeys = { calendar: 'ca', collation: 'co', hourCycle: 'hc', caseFirst: 'kf', numeric: 'kn', numberingSystem: 'nu' };
		function Locale(tag, options) {
			if (!new.target) {
				throw new TypeError("Constructor Intl.Locale requires 'new'");
			}
			if (typeof tag !== 'string' && (typeof tag !== 'object' || tag === null)) {
				throw new TypeError('First argument to Intl.Locale constructor can\'t be empty or missing');
			}
			const parsed = parseTag(localeSlots.has(tag) ? localeSlots.get(tag).tag : String(tag));
			const o = optionsObject(options);
			const language = getOption(o, 'language');
			if (language !== undefined) {
				if (!/^[a-z]{2,3}$|^[a-z]{5,8}$/i.test(language)) {
					throw new RangeError('Incorrect locale information provided');
				}
				parsed.language = language.toLowerCase();
			}
			const script = getOption(o, 'script');
			if (script !== undefined) {
				if (!/^[a-z]{4}$/i.test(script)) {
					throw new RangeError('Incorrect locale information provided');
				}
				parsed.script = script[0].toUpperCase() + script.slice(1).toLowerCase();
			}
			const region = getOption(o, 'region');
			if (region !== undefined) {
				if (!/^(?:[a-z]{2}|\d{3})$/i.test(region)) {
					throw new RangeError('Incorrect locale information provided');
				}
				parsed.region = region.toUpperCase();
			}
			for (const name of localeOptions) {
				let value;
				if (name === 'numeric') {
					value = getOption(o, name, null, undefined, 'boolean');
					value = value === undefined ? undefined : String(value);
				} else if (name === 'hourCycle') {
					value = getOption(o, name, ['h11', 'h12', 'h23', 'h24'], undefined);
				} else if (name === 'caseFirst') {
					value = getOption(o, name, ['upper', 'lower', 'false'], undefined);
				} else {
					value = getType(o, name);
				}
				if (value !== undefined) {
					parsed.keywords.set(localeKeys[name], value);
				}
			}
			localeSlots.set(this, { parsed, tag: tagString(parsed) });
		}
		const localeKeyword = (key) => function () {
			const value = brand(localeSlots, this, `get Intl.Locale.prototype.${key}`).parsed.keywords.get(localeKeys[key]);
			if (key === 'numeric') {
				return value === 'true';
			}
			return value;
		};
		const localeWith = (parsed, changes) => {
			const next = new Locale('und');
			const copy = { ...parsed, ...changes, keywords: new Map(parsed.keywords) };
			localeSlots.set(next, { parsed: copy, tag: tagString(copy) });
			return next;
		};
		defineClass(Locale, 'Locale', 1, null, {
			toString() {
				return brand(localeSlots, this, 'Intl.Locale.prototype.toString').tag;
			},
			maximize() {
				const { parsed } = brand(localeSlots, this, 'Intl.Locale.prototype.maximize');
				const data = localeData(baseOf(parsed));
				return localeWith(parsed, data ? { region: parsed.region || data.region } : {});
			},
			minimize() {
				const { parsed } = brand(localeSlots, this, 'Intl.Locale.prototype.minimize');
				const data = localeData(parsed.language);
				return localeWith(parsed, {
					script: '',
					region: (data && data.region === parsed.region) ? '' : parsed.region,
				});
			},
			getTextInfo() {
				const { parsed } = brand(localeSlots, this, 'Intl.Locale.prototype.getTextInfo');
				return { direction: localeData(baseOf(parsed))?.rtl ? 'rtl' : 'ltr' };
			},
			getWeekInfo() {
				const { parsed } = brand(localeSlots, this, 'Intl.Locale.prototype.getWeekInfo');
				const first = localeData(baseOf(parsed))?.firstDay ?? 1;
				return { firstDay: first === 0 ? 7 : first, weekend: [6, 7], minimalDays: 1 };
			},
		}, {
			baseName() {
				return baseOf(brand(localeSlots, this, 'get Intl.Locale.prototype.baseName').parsed);
			},
			language() {
				return brand(localeSlots, this, 'get Intl.Locale.prototype.language').parsed.language;
			},
			script() {
				return brand(localeSlots, this, 'get Intl.Locale.prototype.script').parsed.script || undefined;
			},
			region() {
				return brand(localeSlots, this, 'get Intl.Locale.prototype.region').parsed.region || undefined;
			},
			calendar: localeKeyword('calendar'),
			collation: localeKeyword('collation'),
			hourCycle: localeKeyword('hourCycle'),
			caseFirst: localeKeyword('caseFirst'),
			numeric: localeKeyword('numeric'),
			numberingSystem: localeKeyword('numberingSystem'),
		});

		const parseQtFormat = (format) => {
			const tokens = [];
			const literal = (text) => {
				const last = tokens[tokens.length - 1];
				if (last?.type === 'literal') {
					last.value += text;
				} else {
					tokens.push({ type: 'literal', value: text });
				}
			};
			const field = (name, width) => tokens.push({ type: 'field', field: name, width });
			for (let index = 0; index < format.length;) {
				const char = format[index];
				if (char === "'") {
					if (format[index + 1] === "'") {
						literal("'");
						index += 2;
						continue;
					}
					const end = format.indexOf("'", index + 1);
					literal(end < 0 ? format.slice(index + 1) : format.slice(index + 1, end));
					index = end < 0 ? format.length : end + 1;
					continue;
				}
				if (['AP', 'ap', 'Ap', 'aP'].some((token) => format.startsWith(token, index))) {
					field('dayPeriod', 'short');
					index += 2;
					continue;
				} else if (char === 'A' || char === 'a') {
					field('dayPeriod', 'short');
					++index;
					continue;
				} else if (!'dMyhHmszt'.includes(char)) {
					literal(char);
					++index;
					continue;
				}
				let end = index;
				while (format[end] === char) {
					++end;
				}
				const count = end - index;
				index = end;
				const digits = count >= 2 ? '2-digit' : 'numeric';
				switch (char) {
				case 'd':
					if (count >= 3) {
						field('weekday', count >= 4 ? 'long' : 'short');
					} else {
						field('day', digits);
					}
					break;
				case 'M': field('month', ['numeric', '2-digit', 'short', 'long'][Math.min(count, 4) - 1]); break;
				case 'y': field('year', count === 2 ? '2-digit' : 'numeric'); break;
				case 'h':
				case 'H': field('hour', digits); break;
				case 'm': field('minute', digits); break;
				case 's': field('second', digits); break;
				case 'z': field('fractionalSecond', 3); break;
				default: field('timeZoneName', 'short'); break;
				}
			}
			return tokens;
		};
		const isField = (token, name) => token?.type === 'field' && token.field === name;
		const isSeparator = (token) => token?.type === 'literal' && (!/\p{L}/u.test(token.value) || /^\s.*\s$/su.test(token.value));
		const cleanup = (tokens) => {
			const result = [];
			for (const token of tokens) {
				const last = result[result.length - 1];
				if (token.type === 'literal' && last?.type === 'literal') {
					last.value += token.value;
				} else {
					result.push({ ...token });
				}
			}
			if (result[0]?.type === 'literal') {
				result[0].value = result[0].value.trimStart();
			}
			const last = result[result.length - 1];
			if (last?.type === 'literal') {
				last.value = last.value.trimEnd();
			}
			return result.filter((token) => token.type !== 'literal' || token.value !== '');
		};
		const removeField = (tokens, name) => {
			let result = tokens.map((token) => ({ ...token }));
			for (;;) {
				const index = result.findIndex((token) => isField(token, name));
				if (index < 0) {
					return cleanup(result);
				}
				let start = index;
				let end = index + 1;
				const next = result[end];
				if (next?.type === 'literal') {
					const attached = /^\p{L}\S*/u.exec(next.value);
					if (attached) {
						const rest = next.value.slice(attached[0].length);
						if (rest) {
							result[end] = { type: 'literal', value: rest };
						} else {
							++end;
						}
					} else if (name === 'year' && end === result.length - 1 && /\p{L}/u.test(next.value)) {
						++end;
					}
				}
				const before = result[start - 1];
				const after = result[end];
				if (before?.type === 'literal' && after?.type === 'literal' && /^\s*\($/.test(before.value) && /^\)\s*$/.test(after.value)) {
					--start;
					++end;
				} else if (start === 0) {
					if (isSeparator(after)) {
						++end;
					}
				} else if (end >= result.length) {
					if (isSeparator(before)) {
						--start;
					}
				} else if (isSeparator(before) && isSeparator(after)) {
					if (after.value.length > before.value.length) {
						++end;
					} else {
						--start;
					}
				} else if (isSeparator(before)) {
					--start;
				} else if (isSeparator(after)) {
					++end;
				}
				result.splice(start, end - start);
			}
		};
		const setWidth = (tokens, name, width) => tokens.map((token) => (isField(token, name) ? { ...token, width } : token));
		const cjk = (language) => language === 'ja' || language === 'zh' || language === 'ko';
		const monthTo = (tokens, width) => tokens.map((token, index) => {
			if (!isField(token, 'month') || width === undefined) {
				return token;
			}
			const textual = width === 'short' || width === 'long' || width === 'narrow';
			const numericPattern = token.width === 'numeric' || token.width === '2-digit';
			const next = tokens[index + 1];
			if (textual && numericPattern && next?.type === 'literal' && /^\p{L}/u.test(next.value)) {
				return { ...token, width: 'numeric' };
			} else if (width === 'numeric' && token.width === '2-digit') {
				return token;
			}
			return { ...token, width };
		});
		const withSeconds = (data) => {
			const tokens = parseQtFormat(data.timeShort);
			const minute = tokens.findIndex((token) => isField(token, 'minute'));
			if (minute < 0 || tokens.some((token) => isField(token, 'second'))) {
				return tokens;
			}
			const separator = tokens[minute - 1]?.type === 'literal' ? tokens[minute - 1].value : ':';
			return [
				...tokens.slice(0, minute + 1),
				{ type: 'literal', value: separator },
				{ type: 'field', field: 'second', width: tokens[minute].width },
				...tokens.slice(minute + 1),
			];
		};

		const datePattern = (format) => {
			const { data, fields, dateStyle, language } = format;
			if (dateStyle) {
				const full = parseQtFormat(data.dateLong);
				switch (dateStyle) {
				case 'full': return cleanup(full);
				case 'long': return removeField(full, 'weekday');
				case 'medium': return monthTo(removeField(full, 'weekday'), 'short');
				default: return cleanup(parseQtFormat(data.dateShort));
				}
			}
			const { weekday, era, year, month, day } = fields;
			if (!weekday && !era && !year && !month && !day) {
				return [];
			}
			const textMonth = month === 'short' || month === 'long' || month === 'narrow';
			let tokens = parseQtFormat(textMonth ? data.dateLong : data.dateShort);
			for (const [name, wanted] of [['weekday', weekday], ['year', year || era], ['month', month], ['day', day]]) {
				if (!wanted) {
					tokens = removeField(tokens, name);
				}
			}
			if (weekday && !tokens.some((token) => isField(token, 'weekday'))) {
				const field = { type: 'field', field: 'weekday', width: weekday };
				tokens = !tokens.length
					? [field]
					: (language === 'ja')
					? [...tokens, { type: 'literal', value: '(' }, field, { type: 'literal', value: ')' }]
					: cjk(language)
					? [...tokens, { type: 'literal', value: ' ' }, field]
					: [field, { type: 'literal', value: language === 'fr' ? ' ' : ', ' }, ...tokens];
			}
			tokens = monthTo(tokens, month);
			tokens = tokens.map((token) => {
				if (token.type !== 'field') {
					return token;
				} else if (token.field === 'weekday') {
					return { ...token, width: weekday };
				} else if (token.field === 'year') {
					return { ...token, width: year ?? 'numeric' };
				} else if (token.field === 'day') {
					return { ...token, width: day === '2-digit' ? '2-digit' : token.width };
				}
				return token;
			});
			if (era) {
				const index = tokens.findIndex((token) => isField(token, 'year'));
				const eraTokens = [{ type: 'literal', value: ' ' }, { type: 'field', field: 'era', width: era }];
				tokens = index < 0 ? [...tokens, ...eraTokens] : [...tokens.slice(0, index + 1), ...eraTokens, ...tokens.slice(index + 1)];
			}
			return cleanup(tokens);
		};
		const timePattern = (format) => {
			const { data, fields, timeStyle } = format;
			let tokens;
			if (timeStyle) {
				if (timeStyle === 'short') {
					tokens = parseQtFormat(data.timeShort);
				} else if (timeStyle === 'medium') {
					tokens = withSeconds(data);
				} else if (timeStyle === 'long') {
					tokens = [...withSeconds(data), { type: 'literal', value: ' ' }, { type: 'field', field: 'timeZoneName', width: 'short' }];
				} else {
					tokens = parseQtFormat(data.timeLong);
					if (!tokens.some((token) => isField(token, 'timeZoneName'))) {
						tokens.push({ type: 'literal', value: ' ' }, { type: 'field', field: 'timeZoneName', width: 'long' });
					}
					tokens = setWidth(tokens, 'timeZoneName', 'long');
				}
			} else {
				const { hour, minute, second, fractionalSecondDigits, dayPeriod, timeZoneName } = fields;
				if (!hour && !minute && !second && !fractionalSecondDigits && !dayPeriod && !timeZoneName) {
					return [];
				}
				tokens = withSeconds(data);
				if (!second && !fractionalSecondDigits) {
					tokens = removeField(tokens, 'second');
				}
				if (!minute) {
					tokens = removeField(tokens, 'minute');
				}
				if (!hour) {
					tokens = removeField(removeField(tokens, 'hour'), 'dayPeriod');
				}
				tokens = tokens.map((token) => {
					if (token.type !== 'field') {
						return token;
					} else if (token.field === 'hour' && hour === '2-digit') {
						return { ...token, width: '2-digit' };
					} else if (token.field === 'minute' && minute === '2-digit') {
						return { ...token, width: '2-digit' };
					} else if (token.field === 'second' && second === '2-digit') {
						return { ...token, width: '2-digit' };
					}
					return token;
				});
				if (fractionalSecondDigits) {
					const index = tokens.findIndex((token) => isField(token, 'second'));
					const fraction = [{ type: 'literal', value: data.decimal }, { type: 'field', field: 'fractionalSecond', width: fractionalSecondDigits }];
					tokens = index < 0 ? [...tokens, ...fraction] : [...tokens.slice(0, index + 1), ...fraction, ...tokens.slice(index + 1)];
				}
				if (dayPeriod && !tokens.some((token) => isField(token, 'dayPeriod'))) {
					tokens.push({ type: 'literal', value: ' ' }, { type: 'field', field: 'dayPeriod', width: dayPeriod });
				}
				if (timeZoneName) {
					tokens.push({ type: 'literal', value: ' ' }, { type: 'field', field: 'timeZoneName', width: timeZoneName });
				}
			}
			if (tokens.some((token) => isField(token, 'hour'))) {
				const twelve = format.hourCycle === 'h11' || format.hourCycle === 'h12';
				const hasPeriod = tokens.some((token) => isField(token, 'dayPeriod'));
				const width = (fields.hour === '2-digit') ? '2-digit' : 'numeric';
				if (twelve && !hasPeriod) {
					const zone = tokens.findIndex((token) => isField(token, 'timeZoneName'));
					const period = [{ type: 'literal', value: ' ' }, { type: 'field', field: 'dayPeriod', width: 'short' }];
					tokens = setWidth(zone < 0 ? [...tokens, ...period] : [...tokens.slice(0, zone - 1), ...period, ...tokens.slice(zone - 1)], 'hour', width);
				} else if (!twelve && hasPeriod && !fields.dayPeriod) {
					tokens = removeField(tokens, 'dayPeriod');
				}
				if (!twelve && !tokens.some((token) => isField(token, 'minute')) && hourSuffixes[format.language]) {
					const index = tokens.findIndex((token) => isField(token, 'hour'));
					tokens = [...tokens.slice(0, index + 1), { type: 'literal', value: hourSuffixes[format.language] }, ...tokens.slice(index + 1)];
				}
			}
			return cleanup(tokens);
		};
		const resolveZone = (raw) => {
			const local = { kind: 'local', id: defaultsOf().timeZone || 'UTC' };
			if (raw === undefined) {
				return local;
			}
			const text = String(raw);
			const upper = text.toUpperCase();
			if (utcZones.includes(upper)) {
				return { kind: 'utc', id: 'UTC' };
			} else if (upper === local.id.toUpperCase()) {
				return local;
			}
			const offset = /^([+-])(\d{2})(?::?(\d{2}))?$/.exec(text);
			if (offset && Number(offset[2]) <= 23 && Number(offset[3] ?? 0) <= 59) {
				const minutes = (Number(offset[2]) * 60 + Number(offset[3] ?? 0)) * (offset[1] === '-' ? -1 : 1);
				return { kind: 'offset', id: `${offset[1]}${offset[2]}:${offset[3] ?? '00'}`, offset: minutes };
			}
			throw new RangeError(`Invalid time zone specified: ${text}`);
		};
		const fieldsOf = (ms, zone) => {
			if (zone.kind === 'local') {
				const date = new Date(ms);
				return {
					year: date.getFullYear(),
					month: date.getMonth(),
					day: date.getDate(),
					weekday: date.getDay(),
					hour: date.getHours(),
					minute: date.getMinutes(),
					second: date.getSeconds(),
					ms: date.getMilliseconds(),
					offset: -date.getTimezoneOffset(),
				};
			}
			const offset = zone.kind === 'offset' ? zone.offset : 0;
			const date = new Date(ms + offset * 60000);
			return {
				year: date.getUTCFullYear(),
				month: date.getUTCMonth(),
				day: date.getUTCDate(),
				weekday: date.getUTCDay(),
				hour: date.getUTCHours(),
				minute: date.getUTCMinutes(),
				second: date.getUTCSeconds(),
				ms: date.getUTCMilliseconds(),
				offset,
			};
		};
		const zoneName = (format, width, ms, offset) => {
			const long = width === 'long' || width === 'longGeneric' || width === 'longOffset';
			const gmt = () => {
				const sign = offset < 0 ? '-' : '+';
				const hours = Math.floor(Math.abs(offset) / 60);
				const minutes = Math.abs(offset) % 60;
				return long
					? `GMT${sign}${pad2(hours)}:${pad2(minutes)}`
					: `GMT${sign}${hours}${minutes ? `:${pad2(minutes)}` : ''}`;
			};
			const { zone } = format;
			if (width === 'shortOffset' || width === 'longOffset' || zone.kind === 'offset') {
				return gmt();
			} else if (zone.kind === 'utc') {
				return long ? (utcNames[format.language] ?? utcNames.en) : 'UTC';
			}
			const name = natives.intlZoneName(ms, format.base, false, long);
			if (!name || name.startsWith('(UTC') || (!long && (name.length > 5 || /\s/.test(name)))) {
				return gmt();
			}
			return name;
		};
		const hourOf = (hour, cycle) => {
			switch (cycle) {
			case 'h11': return hour % 12;
			case 'h12': return hour % 12 || 12;
			case 'h24': return hour || 24;
			default: return hour;
			}
		};
		const renderParts = (format, tokens, ms) => {
			const time = fieldsOf(ms, format.zone);
			const hasDay = tokens.some((token) => isField(token, 'day'));
			const hasEra = tokens.some((token) => isField(token, 'era'));
			const { data, zero } = format;
			const number = (value, width) => transliterate(width === '2-digit' ? pad2(value) : String(value), zero);
			const parts = tokens.map((token) => {
				if (token.type === 'literal') {
					return { type: 'literal', value: token.value };
				}
				const { field, width } = token;
				switch (field) {
				case 'year': {
					const year = (hasEra && time.year <= 0) ? 1 - time.year : time.year;
					return {
						type: 'year',
						value: width === '2-digit' ? number(Math.abs(year) % 100, '2-digit') : transliterate(String(year), zero),
					};
				}
				case 'month':
					if (width === 'numeric' || width === '2-digit') {
						return { type: 'month', value: number(time.month + 1, width) };
					}
					return { type: 'month', value: data[hasDay ? 'months' : 'standaloneMonths'][width][time.month] };
				case 'day': return { type: 'day', value: number(time.day, width) };
				case 'weekday': return { type: 'weekday', value: data[hasDay ? 'days' : 'standaloneDays'][width][time.weekday] };
				case 'era': {
					const names = eraNames[format.language] ?? eraNames.en;
					return { type: 'era', value: names[width][time.year > 0 ? 1 : 0] };
				}
				case 'hour': return { type: 'hour', value: number(hourOf(time.hour, format.hourCycle), width) };
				case 'minute': return { type: 'minute', value: number(time.minute, width) };
				case 'second': return { type: 'second', value: number(time.second, width) };
				case 'fractionalSecond': return { type: 'fractionalSecond', value: transliterate(String(time.ms).padStart(3, '0').slice(0, width), zero) };
				case 'dayPeriod': return { type: 'dayPeriod', value: time.hour < 12 ? data.am : data.pm };
				default: return { type: 'timeZoneName', value: zoneName(format, width, ms, time.offset) };
				}
			});
			return mergeLiterals(parts);
		};
		const toTime = (date) => {
			const value = date === undefined ? Date.now() : Number(date);
			if (!Number.isFinite(value) || Math.abs(value) > 8.64e15) {
				throw new RangeError('Invalid time value');
			}
			return Math.trunc(value) + 0;
		};
		const createDateTimeFormat = (locales, options, required, defaultsKind) => {
			const o = toObject(options);
			getOption(o, 'localeMatcher', matchers, 'best fit');
			getType(o, 'calendar');
			const requestedNumbering = getType(o, 'numberingSystem');
			const hour12 = getOption(o, 'hour12', null, undefined, 'boolean');
			let hourCycle = getOption(o, 'hourCycle', ['h11', 'h12', 'h23', 'h24'], undefined);
			if (hour12 !== undefined) {
				hourCycle = undefined;
			}
			const resolved = resolveLocale(locales, ['ca', 'hc', 'nu']);
			const numberingSystem = numberingOf(resolved, requestedNumbering);
			const zone = resolveZone(o.timeZone);
			const fields = {};
			for (const [name, values] of dateComponents) {
				fields[name] = values
					? getOption(o, name, values, undefined)
					: (o[name] === undefined ? undefined : defaultNumber(o[name], 1, 3, undefined, name));
			}
			getOption(o, 'formatMatcher', ['basic', 'best fit'], 'best fit');
			const dateStyle = getOption(o, 'dateStyle', styles, undefined);
			const timeStyle = getOption(o, 'timeStyle', styles, undefined);
			if (dateStyle || timeStyle) {
				const explicit = Object.keys(fields).find((key) => fields[key] !== undefined);
				if (explicit) {
					throw new TypeError(`Can't set option ${explicit} when ${dateStyle ? 'dateStyle' : 'timeStyle'} is used`);
				} else if (required === 'date' && !dateStyle) {
					throw new TypeError('Invalid option : timeStyle');
				} else if (required === 'time' && !timeStyle) {
					throw new TypeError('Invalid option : dateStyle');
				}
			} else {
				let needDefaults = true;
				if (required === 'date' || required === 'any') {
					if (['weekday', 'year', 'month', 'day'].some((key) => fields[key] !== undefined)) {
						needDefaults = false;
					}
				}
				if (required === 'time' || required === 'any') {
					if (['dayPeriod', 'hour', 'minute', 'second', 'fractionalSecondDigits'].some((key) => fields[key] !== undefined)) {
						needDefaults = false;
					}
				}
				if (needDefaults && (defaultsKind === 'date' || defaultsKind === 'all')) {
					fields.year = fields.month = fields.day = 'numeric';
				}
				if (needDefaults && (defaultsKind === 'time' || defaultsKind === 'all')) {
					fields.hour = fields.minute = fields.second = 'numeric';
				}
			}
			const data = resolved.data;
			const localeCycle = parseQtFormat(data.timeLong).some((token) => isField(token, 'dayPeriod')) ? 'h12' : 'h23';
			const extensionCycle = ['h11', 'h12', 'h23', 'h24'].includes(resolved.extension.get('hc')) ? resolved.extension.get('hc') : undefined;
			const cycle = hour12 === true
				? 'h12'
				: hour12 === false
				? 'h23'
				: hourCycle ?? extensionCycle ?? localeCycle;
			const format = {
				locale: localeString(resolved, {
					nu: numberingSystem,
					hc: (hour12 === undefined && hourCycle === undefined) ? extensionCycle : undefined,
				}),
				base: resolved.base,
				language: resolved.language,
				region: resolved.region,
				data,
				numberingSystem,
				zero: numberingZeros[numberingSystem],
				zone,
				fields,
				dateStyle,
				timeStyle,
				hourCycle: cycle,
			};
			format.dateTokens = datePattern(format);
			format.timeTokens = timePattern(format);
			const glue = (dateTimeGlue[format.language] ?? [', ', ', '])[(dateStyle === 'full' || dateStyle === 'long') ? 0 : 1];
			format.glue = glue;
			format.tokens = (format.dateTokens.length && format.timeTokens.length)
				? [...format.dateTokens, { type: 'literal', value: glue }, ...format.timeTokens]
				: [...format.dateTokens, ...format.timeTokens];
			format.hasHour = format.tokens.some((token) => isField(token, 'hour'));
			return format;
		};
		const dateResolved = (format) => {
			const result = {
				locale: format.locale,
				calendar: 'gregory',
				numberingSystem: format.numberingSystem,
				timeZone: format.zone.id,
			};
			if (format.hasHour) {
				result.hourCycle = format.hourCycle;
				result.hour12 = format.hourCycle === 'h11' || format.hourCycle === 'h12';
			}
			if (format.dateStyle || format.timeStyle) {
				if (format.dateStyle) {
					result.dateStyle = format.dateStyle;
				}
				if (format.timeStyle) {
					result.timeStyle = format.timeStyle;
				}
				return result;
			}
			for (const [name] of dateComponents) {
				const token = format.tokens.find((item) => isField(item, name === 'fractionalSecondDigits' ? 'fractionalSecond' : name));
				const value = format.fields[name];
				if (value === undefined) {
					continue;
				} else if (token && (value === 'numeric' || value === '2-digit') && (token.width === 'numeric' || token.width === '2-digit')) {
					result[name] = token.width;
				} else {
					result[name] = value;
				}
			}
			return result;
		};
		const dateRangeParts = (format, start, end) => {
			if (start === undefined || end === undefined) {
				throw new TypeError('startDate or endDate is undefined');
			}
			const x = toTime(start);
			const y = toTime(end);
			const tag = (parts, source) => parts.map((part) => ({ ...part, source }));
			const separator = rangeSeparators[format.language] ?? ' – ';
			const a = renderParts(format, format.tokens, x);
			const b = renderParts(format, format.tokens, y);
			if (join(a) === join(b)) {
				return tag(a, 'shared');
			}
			const fa = fieldsOf(x, format.zone);
			const fb = fieldsOf(y, format.zone);
			const sameDay = fa.year === fb.year && fa.month === fb.month && fa.day === fb.day;
			if (sameDay && format.dateTokens.length && format.timeTokens.length) {
				return mergeLiterals([
					...tag(renderParts(format, format.dateTokens, x), 'shared'),
					{ type: 'literal', value: format.glue, source: 'shared' },
					...tag(renderParts(format, format.timeTokens, x), 'startRange'),
					{ type: 'literal', value: separator, source: 'shared' },
					...tag(renderParts(format, format.timeTokens, y), 'endRange'),
				]);
			}
			return [...tag(a, 'startRange'), { type: 'literal', value: separator, source: 'shared' }, ...tag(b, 'endRange')];
		};

		function DateTimeFormat(locales, options) {
			if (!new.target) {
				return new DateTimeFormat(locales, options);
			}
			dateSlots.set(this, createDateTimeFormat(locales, options, 'any', 'date'));
		}
		defineClass(DateTimeFormat, 'DateTimeFormat', 0, dateSlots, {
			formatToParts(date) {
				const format = brand(dateSlots, this, 'Intl.DateTimeFormat.prototype.formatToParts');
				return renderParts(format, format.tokens, toTime(date));
			},
			formatRange(start, end) {
				return join(dateRangeParts(brand(dateSlots, this, 'Intl.DateTimeFormat.prototype.formatRange'), start, end));
			},
			formatRangeToParts(start, end) {
				return dateRangeParts(brand(dateSlots, this, 'Intl.DateTimeFormat.prototype.formatRangeToParts'), start, end);
			},
			resolvedOptions() {
				return dateResolved(brand(dateSlots, this, 'Intl.DateTimeFormat.prototype.resolvedOptions'));
			},
		}, {
			format: boundGetter(dateSlots, 'get Intl.DateTimeFormat.prototype.format', (slot) => (date) => join(renderParts(slot, slot.tokens, toTime(date)))),
		});

		const Intl = {};
		Object.defineProperty(Intl, Symbol.toStringTag, { value: 'Intl', configurable: true });
		define(Intl, 'Collator', Collator);
		define(Intl, 'DateTimeFormat', DateTimeFormat);
		define(Intl, 'ListFormat', ListFormat);
		define(Intl, 'Locale', Locale);
		define(Intl, 'NumberFormat', NumberFormat);
		define(Intl, 'PluralRules', PluralRules);
		define(Intl, 'RelativeTimeFormat', RelativeTimeFormat);
		define(Intl, 'getCanonicalLocales', function getCanonicalLocales(locales) {
			return canonicalizeList(locales);
		});
		define(Intl, 'supportedValuesOf', function supportedValuesOf(key) {
			switch (String(key)) {
			case 'calendar': return ['gregory'];
			case 'collation': return ['default'];
			case 'currency': return Object.keys({ ...currencySymbols, ...narrowCurrencySymbols, ...currencyDigits }).sort();
			case 'numberingSystem': return Object.keys(numberingZeros).sort();
			case 'timeZone': return [...new Set([defaultsOf().timeZone, 'UTC'])].sort();
			case 'unit': return [...sanctionedUnits];
			default: throw new RangeError(`Invalid key : ${String(key)}`);
			}
		});
		Object.defineProperty(globalThis, 'Intl', { value: Intl, writable: true, configurable: true });

		const cached = new Map();
		const formatter = (kind, locales, options, make) => {
			if (options !== undefined || (locales !== undefined && typeof locales !== 'string')) {
				return make();
			}
			const key = `${kind}|${locales ?? ''}`;
			let result = cached.get(key);
			if (!result) {
				result = make();
				if (cached.size > 64) {
					cached.clear();
				}
				cached.set(key, result);
			}
			return result;
		};
		const patch = (prototype, name, length, method) => {
			Object.defineProperty(method, 'name', { value: name, configurable: true });
			Object.defineProperty(method, 'length', { value: length, configurable: true });
			define(prototype, name, method);
		};
		const thisNumber = Number.prototype.valueOf;
		const thisBigInt = BigInt.prototype.valueOf;
		const thisTime = Date.prototype.getTime;
		patch(Number.prototype, 'toLocaleString', 0, function (locales, options) {
			const value = thisNumber.call(this);
			const format = formatter('number', locales, options, () => createNumberFormat(locales, options));
			return join(formatNumberParts(format, value));
		});
		patch(BigInt.prototype, 'toLocaleString', 0, function (locales, options) {
			const value = thisBigInt.call(this);
			const format = formatter('number', locales, options, () => createNumberFormat(locales, options));
			return join(formatNumberParts(format, value));
		});
		const datePatch = (name, required, defaultsKind) => {
			patch(Date.prototype, name, 0, function (locales, options) {
				const time = thisTime.call(this);
				if (Number.isNaN(time)) {
					return 'Invalid Date';
				}
				const format = formatter(name, locales, options, () => createDateTimeFormat(locales, options, required, defaultsKind));
				return join(renderParts(format, format.tokens, time));
			});
		};
		datePatch('toLocaleString', 'any', 'all');
		datePatch('toLocaleDateString', 'date', 'date');
		datePatch('toLocaleTimeString', 'time', 'time');
		patch(String.prototype, 'localeCompare', 1, function (that, locales, options) {
			if (this === undefined || this === null) {
				throw new TypeError('String.prototype.localeCompare called on null or undefined');
			}
			const slot = (options === undefined && (locales === undefined || typeof locales === 'string'))
				? formatter('collator', locales, undefined, () => collatorSlots.get(new Collator(locales)))
				: collatorSlots.get(new Collator(locales, options));
			return collate(slot, String(this), String(that));
		});
	};

	globalThis.__teleExtensions.push({
		name: 'intl',
		globals(natives) {
			install(natives);
		},
	});
})();
