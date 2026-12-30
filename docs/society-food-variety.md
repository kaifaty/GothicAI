# Food variety and portion energy

## How it works now

In [Society Lab](society-village.md#current-v11), one ration is a full
meal equivalent. [consumeEnergy](../Jivat/common/society/sim.cpp) credits
1,000 kcal at consumption. A partial gather earns the worked fraction.
[Buying stock](../Jivat/common/society/social.cpp) moves food. A paid
meal credits intake immediately, while [carried food](../Jivat/common/society/decide.cpp)
credits it when eaten. One takeaway in #3345 still represents 1,000 kcal.
There is no product-specific energy in this calculation.

Activity changes expenditure. The [calibration examples](../reports/society/2026-12-30-nutrition/README.md)
cost 2,050 kcal for a guard day and 3,037.5 for a farm day.
Two full rations leave the first 50 kcal short and the second 1,037.5
short. These are model scenarios. Appetite, reserve and accumulated
depletion answer different questions.

## Reference portions

Use modern foods as explicit proxies. [Health Canada, Nutrient Value of Some Common Foods](https://www.canada.ca/en/health-canada/services/food-nutrition/healthy-eating/nutrient-data/nutrient-value-some-common-foods-2008.html)
provides the serving masses and energies below except for the fresh curd.
For that row use the [Norwegian Food Composition Table, quark](https://www.matvaretabellen.no/en/quark-7-fat/).
Recipe, water content and fat fraction matter. A generic name cannot
establish energy, shelf life or the composition of a historical recipe.

| Product proxy | Serving | kcal per serving | Approx. kcal per 100 g |
|---|---:|---:|---:|
| Rye bread | 35 g slice | 91 | 260 |
| Whole milk, 3.3% fat | 250 mL (258 g) | 155 | 60 |
| Cheddar | 50 g | 202 | 404 |
| Fresh curd (quark, 7% fat) | 100 g | 108 | 108 |
| Cooked pork bratwurst | 75 g | 184 | 245 |
| Beer, 5% alcohol by volume | 342 g | 140 | 41 |

Five slices of rye, cheese, sausage and milk total 996 kcal. The same
foods can make a 659 kcal packed lunch (three slices, cheese and sausage)
and a 337 kcal breakfast (two slices and milk). A buyer with limited
cash could afford one of these before a whole meal. Whether a seller
can divide stock profitably is an economic question. A beer supplies
140 kcal in this example. Track it separately from solid food and keep
it out of the first emergency meal trial. Thirst remains outside scope.

## Plan and log

Research only. No product rules, new settings or changes to v11.
Keep #3345 as the control for changing the number of full meals sold.

1. Replay consumption offline with the 996 kcal basket. Hold purchases,
   timing and activity fixed. Attribute every 4 kcal difference per full
   meal to this change and reconcile reserve, overflow and unmet energy
   with the [nutrition audit](../scripts/society_nutrition.py). This
   estimates sensitivity to energy assumptions only.
2. Compare that same basket sold whole against the 659 and 337 kcal
   components sold separately. Hold total stock energy, combined price,
   levy and opening times fixed. Keep the two integer prices positive
   and summing to the whole price. Debit each component once, retain
   age and origin through sharing and record waste. Scale appetite
   relief by the consumed fraction in both arms. Never grant two full
   hunger resets for the same basket.
3. Predict fewer missed purchases and less uncovered expenditure among
   cash-poor workers on duty. Use the same six seeds and both layouts
   at days 7, 30 and 365. Track who eats, hunger on and off duty,
   depleted days, calories per coin, attendance, seller income and
   displaced losses to partners and other buyers. Reject a gain from
   duplicated energy, lost revenue through rounding or displaced hunger.
4. Only then test shorter shelf life for milk and fresh curd against
   processing into cheese. Specify yields, labor and whey or other
   losses first. Never credit both the original milk and its products.
   Compare kcal preserved after waste with kcal and time spent processing.
