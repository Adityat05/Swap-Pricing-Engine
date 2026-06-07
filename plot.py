import pandas as pd
import matplotlib.pyplot as plt

# Read the updated CSV with the 5 columns: Day, Cash_Linear, Cash_AQ, Swap_Linear, Swap_AQ
df = pd.read_csv('CurvePlotData.csv')

# Plot 1: Cash Curve (Linear vs Averaged Quadratic)
plt.figure(figsize=(10, 5))
# Plot the linear line as dashed and slightly transparent
plt.plot(df['Day'], df['Cash_Linear'], color='red', linestyle='--', alpha=0.6, label='Cash (Linear)')
# Plot the smoothed line as solid and thicker
plt.plot(df['Day'], df['Cash_AQ'], color='darkred', linewidth=2, label='Cash (Averaged Quadratic)')

plt.title('Q1: Cash Instrument Discount Curve (Linear vs AQ)')
plt.xlabel('Days')
plt.ylabel('Discount Factor (DF)')
plt.legend()
plt.grid(True)
plt.tight_layout() # Ensures labels don't get cut off
plt.savefig('CashCurve.png')


# Plot 2: Swap Curve (Linear vs Averaged Quadratic)
plt.figure(figsize=(10, 5))
# Plot the linear line as dashed and slightly transparent
plt.plot(df['Day'], df['Swap_Linear'], color='blue', linestyle='--', alpha=0.6, label='Swap (Linear)')
# Plot the smoothed line as solid and thicker
plt.plot(df['Day'], df['Swap_AQ'], color='darkblue', linewidth=2, label='Swap (Averaged Quadratic)')

plt.title('Q1: Swap Instrument Discount Curve (Linear vs AQ)')
plt.xlabel('Days')
plt.ylabel('Discount Factor (DF)')
plt.legend()
plt.grid(True)
plt.tight_layout()
plt.savefig('SwapCurve.png')

plt.show()